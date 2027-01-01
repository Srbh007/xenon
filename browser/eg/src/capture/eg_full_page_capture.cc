// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/capture/eg_full_page_capture.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/eg/capture/eg_capture_plan.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/simple_message_box.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"

namespace eg::capture {

namespace {

// Why 30 s: a very long page can take several seconds to paint; longer
// than this means the renderer is stuck, and the capture gives up (R7).
constexpr base::TimeDelta kCaptureTimeout = base::Seconds(30);

// Runs on the thread pool: reads the screenshot reply, decodes the PNG and
// writes it to a new file in `dir`. Returns the file, or empty on error.
// Why off the UI thread: the reply can be tens of MB of base64 (B5).
base::FilePath WriteScreenshot(const base::FilePath& dir,
                               const std::string& file_name,
                               const std::string& reply) {
  base::DictValue result;
  std::string error;
  if (ParseResponse(reply, kScreenshotId, &result, &error) !=
      ResponseKind::kResult) {
    LOG(ERROR) << "Full-page screenshot: capture failed: " << error;
    return base::FilePath();
  }
  const std::string* data = result.FindString("data");
  std::optional<std::vector<uint8_t>> png =
      data ? base::Base64Decode(*data) : std::nullopt;
  if (!png || png->empty()) {
    LOG(ERROR) << "Full-page screenshot: reply has no PNG data";
    return base::FilePath();
  }
  if (!base::CreateDirectory(dir)) {
    LOG(ERROR) << "Full-page screenshot: cannot create " << dir;
    return base::FilePath();
  }
  const base::FilePath path =
      base::GetUniquePath(dir.AppendASCII(file_name));
  if (path.empty()) {
    LOG(ERROR) << "Full-page screenshot: no free file name in " << dir;
    return base::FilePath();
  }
  if (!base::WriteFile(path, *png)) {
    LOG(ERROR) << "Full-page screenshot: cannot write " << path;
    return base::FilePath();
  }
  return path;
}

// Tells the user, in a small non-blocking dialog over the page's window.
// Why a message box, not an infobar: 159 only lets allowlisted classes
// create infobars (ConfirmInfoBarCreationAllowlist), and adding us there
// means another Chromium file. Nothing is shown if the tab has closed.
void TellUser(base::WeakPtr<content::WebContents> web_contents,
              const std::u16string& message) {
  if (!web_contents) {
    return;
  }
  chrome::ShowWarningMessageBoxAsync(web_contents->GetTopLevelNativeWindow(),
                                     GetFullPageScreenshotLabel(), message);
}

void TellUserFailed(base::WeakPtr<content::WebContents> web_contents) {
  TellUser(web_contents, u"Couldn't take a full-page screenshot.");
}

// Back on the UI thread: shows the saved file so the user sees where it is,
// and says so when the page was too large and got cut.
void OnScreenshotWritten(base::WeakPtr<content::WebContents> web_contents,
                         base::WeakPtr<Profile> profile,
                         bool truncated,
                         const base::FilePath& path) {
  if (path.empty()) {
    TellUserFailed(web_contents);
    return;
  }
  if (profile) {
    platform_util::ShowItemInFolder(profile.get(), path);
  }
  if (truncated) {
    TellUser(web_contents,
             u"The page is too large, so the screenshot was cut short.");
  }
}

// One capture. It owns itself: created by CaptureFullPage(), deleted (on a
// later task, so never inside a DevTools callback) by Finish().
class FullPageCapture : public content::DevToolsAgentHostClient,
                        public content::WebContentsObserver {
 public:
  explicit FullPageCapture(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents) {}

  FullPageCapture(const FullPageCapture&) = delete;
  FullPageCapture& operator=(const FullPageCapture&) = delete;

  ~FullPageCapture() override {
    if (host_) {
      host_->DetachClient(this);
    }
  }

  // Why the folder and name now: the profile and the page may be gone by
  // the time the reply comes back.
  void Start() {
    content::WebContents* contents = web_contents();
    Profile* profile =
        Profile::FromBrowserContext(contents->GetBrowserContext());
    profile_ = profile->GetWeakPtr();
    download_dir_ = DownloadPrefs::FromBrowserContext(profile)->DownloadPath();
    base::Time::Exploded now;
    base::Time::Now().LocalExplode(&now);
    file_name_ =
        BuildFileName(contents->GetLastCommittedURL().host(), now);

    host_ = content::DevToolsAgentHost::GetOrCreateFor(contents);
    if (!host_ || !host_->AttachClient(this)) {
      host_ = nullptr;
      Finish("cannot attach to the page");
      return;
    }
    timeout_.Start(FROM_HERE, kCaptureTimeout,
                   base::BindOnce(&FullPageCapture::Finish,
                                  weak_factory_.GetWeakPtr(),
                                  std::string("timed out")));
    Send(BuildLayoutMetricsRequest());
  }

 private:
  // content::DevToolsAgentHostClient:
  void DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                               base::span<const uint8_t> message) override {
    if (finished_) {
      return;
    }
    std::string json(message.begin(), message.end());
    if (!sent_screenshot_) {
      OnLayoutMetricsMessage(json);
      return;
    }
    // Why no parse here: the screenshot reply is large, so the thread pool
    // parses and decodes it.
    if (!IsReplyTo(json, kScreenshotId)) {
      return;
    }
    timeout_.Stop();
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&WriteScreenshot, download_dir_, file_name_,
                       std::move(json)),
        base::BindOnce(&OnScreenshotWritten, web_contents()->GetWeakPtr(),
                       profile_, truncated_));
    Finish(std::string());
  }

  void AgentHostClosed(content::DevToolsAgentHost* agent_host) override {
    host_ = nullptr;
    Finish("page closed");
  }

  // content::WebContentsObserver:
  void WebContentsDestroyed() override {
    // Why Observe first: nobody is left to tell, so Finish() stays quiet.
    Observe(nullptr);
    Finish("tab closed");
  }

  // Reads the layout size and asks for the screenshot of the whole page.
  void OnLayoutMetricsMessage(const std::string& json) {
    base::DictValue result;
    std::string error;
    switch (ParseResponse(json, kLayoutMetricsId, &result, &error)) {
      case ResponseKind::kOther:
        return;
      case ResponseKind::kError:
        Finish(error);
        return;
      case ResponseKind::kResult:
        break;
    }
    std::optional<CaptureClip> clip = ClipFromLayoutMetrics(result);
    if (!clip) {
      Finish("page has no size");
      return;
    }
    if (clip->truncated) {
      LOG(WARNING) << "Full-page screenshot: page cut to " << clip->width
                   << "x" << clip->height << " CSS px";
    }
    truncated_ = clip->truncated;
    sent_screenshot_ = true;
    Send(BuildScreenshotRequest(*clip));
  }

  void Send(const std::string& json) {
    host_->DispatchProtocolMessage(this, base::as_byte_span(json));
  }

  // Ends the capture once; `error` is empty on success. Deletion is posted
  // because this often runs inside a DevTools or observer callback.
  void Finish(std::string error) {
    if (finished_) {
      return;
    }
    finished_ = true;
    timeout_.Stop();
    if (!error.empty()) {
      LOG(ERROR) << "Full-page screenshot: " << error;
      if (web_contents()) {
        TellUserFailed(web_contents()->GetWeakPtr());
      }
    }
    Observe(nullptr);
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                               this);
  }

  scoped_refptr<content::DevToolsAgentHost> host_;
  base::WeakPtr<Profile> profile_;
  base::FilePath download_dir_;
  std::string file_name_;
  bool sent_screenshot_ = false;
  bool truncated_ = false;
  bool finished_ = false;
  base::OneShotTimer timeout_;
  base::WeakPtrFactory<FullPageCapture> weak_factory_{this};
};

}  // namespace

std::u16string GetFullPageScreenshotLabel() {
  return u"Full-page screenshot";
}

bool CanCaptureFullPage(content::WebContents* web_contents) {
  if (!web_contents || web_contents->IsCrashed()) {
    return false;
  }
  // Why only these: DevTools may not attach to WebUI pages as an untrusted
  // client, and other schemes have nothing worth a screenshot.
  const GURL& url = web_contents->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsFile()) {
    return false;
  }
  // Why: the capture goes through DevTools, so it obeys the
  // DeveloperToolsAvailability policy (and its per-extension rules).
  return DevToolsWindow::AllowDevToolsFor(
      Profile::FromBrowserContext(web_contents->GetBrowserContext()),
      web_contents);
}

void CaptureFullPage(content::WebContents* web_contents) {
  if (!CanCaptureFullPage(web_contents)) {
    return;
  }
  // Why a raw new: the object owns itself and deletes itself in Finish().
  (new FullPageCapture(web_contents))->Start();
}

}  // namespace eg::capture
