// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/welcome/eg_welcome_importer.h"

#include <stddef.h>

#include <string_view>
#include <utility>

#include "base/containers/circular_deque.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/importer/brave_external_process_importer_host.h"
#include "chrome/browser/importer/importer_list.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/profile.h"
#include "components/user_data_importer/common/importer_data_types.h"

namespace eg::welcome {

namespace {

// Why a prefix: ids stay opaque to the page but are easy to tell apart from
// the P2-12 importer's ids in logs.
constexpr std::string_view kIdPrefix = "chrome-";

WelcomeImporter::Factory& GetFactory() {
  static base::NoDestructor<WelcomeImporter::Factory> factory;
  return *factory;
}

// Counts the set bits of an ImportItem mask, for the progress percent.
int CountItems(uint16_t items) {
  int count = 0;
  for (; items; items &= items - 1) {
    ++count;
  }
  return count;
}

class ChromeProfileImporter : public WelcomeImporter,
                              public importer::ImporterProgressObserver {
 public:
  explicit ChromeProfileImporter(Profile* profile) : profile_(profile) {}

  ChromeProfileImporter(const ChromeProfileImporter&) = delete;
  ChromeProfileImporter& operator=(const ChromeProfileImporter&) = delete;

  ~ChromeProfileImporter() override {
    // Why: the host deletes itself in Cancel(); with no observer it cannot
    // call back into this object while it goes.
    if (host_) {
      ExternalProcessImporterHost* host = host_;
      host_ = nullptr;
      host->set_observer(nullptr);
      host->Cancel();
    }
  }

  // WelcomeImporter:
  void GetChromeProfiles(SourcesCallback callback) override {
    if (list_ready_) {
      std::move(callback).Run(ListSources());
      return;
    }
    waiting_.push_back(std::move(callback));
    EnsureDetecting();
  }

  void Import(const std::vector<std::string>& source_ids,
              ProgressCallback progress,
              FinishedCallback finished) override {
    progress_ = std::move(progress);
    finished_ = std::move(finished);
    for (const std::string& id : source_ids) {
      queue_.push_back(id);
    }
    // Why: an Import() before the list is read waits for it, so a page that
    // calls Import() first still gets real answers.
    if (!list_ready_) {
      EnsureDetecting();
      return;
    }
    StartNext();
  }

  // importer::ImporterProgressObserver:
  void ImportStarted() override { ReportProgress(0); }
  void ImportItemStarted(user_data_importer::ImportItem item) override {}
  void ImportItemEnded(user_data_importer::ImportItem item) override {
    ++items_done_;
    const int percent =
        items_total_ > 0 ? items_done_ * 100 / items_total_ : 100;
    // Why 99 at most: 100 means done, which only ImportEnded() knows.
    ReportProgress(static_cast<uint8_t>(percent < 99 ? percent : 99));
  }
  void ImportEnded() override {
    host_ = nullptr;
    const std::string id = std::move(current_id_);
    current_id_.clear();
    // Why "any item ended": a locked or unreadable Chrome profile (Chrome is
    // still running) ends the headless import with no item at all.
    const bool success = items_done_ > 0;
    if (success) {
      ReportProgress(100);
    }
    if (finished_) {
      finished_.Run(id, success);
    }
    // Why posted: the host is still on the stack and deletes itself next.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ChromeProfileImporter::StartNext,
                                  weak_factory_.GetWeakPtr()));
  }

 private:
  // Starts ImporterList detection once; replies and queued imports follow.
  void EnsureDetecting() {
    if (list_) {
      return;
    }
    list_ = std::make_unique<ImporterList>();
    // Why not interactive profiles: those need a dialog (Firefox master
    // password); the welcome page only imports Chrome.
    list_->DetectSourceProfiles(
        g_browser_process->GetApplicationLocale(),
        /*include_interactive_profiles=*/false,
        base::BindOnce(&ChromeProfileImporter::OnListReady,
                       weak_factory_.GetWeakPtr()));
  }

  void OnListReady() {
    list_ready_ = true;
    std::vector<SourcesCallback> waiting;
    waiting.swap(waiting_);
    for (SourcesCallback& callback : waiting) {
      std::move(callback).Run(ListSources());
    }
    StartNext();
  }

  std::vector<ChromeSource> ListSources() const {
    std::vector<ChromeSource> sources;
    for (size_t i = 0; i < list_->count(); ++i) {
      const user_data_importer::SourceProfile& source =
          list_->GetSourceProfileAt(i);
      if (source.importer_type != user_data_importer::TYPE_CHROME) {
        continue;
      }
      ChromeSource out;
      out.source_id = std::string(kIdPrefix) + base::NumberToString(i);
      out.name = base::UTF16ToUTF8(source.profile.empty() ? source.importer_name
                                                          : source.profile);
      sources.push_back(std::move(out));
    }
    return sources;
  }

  // Returns the list index for `id`, or false for an id this object did not
  // hand out (or one that is not a Chrome profile).
  bool FindSource(const std::string& id, size_t* index) const {
    std::string_view view(id);
    if (!view.starts_with(kIdPrefix) ||
        !base::StringToSizeT(view.substr(kIdPrefix.size()), index) ||
        *index >= list_->count()) {
      return false;
    }
    return list_->GetSourceProfileAt(*index).importer_type ==
           user_data_importer::TYPE_CHROME;
  }

  // Why one at a time: ExternalProcessImporterHost imports one source per
  // host, and parallel imports into one profile would race on its models.
  void StartNext() {
    while (!host_ && !queue_.empty()) {
      std::string id = std::move(queue_.front());
      queue_.pop_front();
      size_t index = 0;
      if (!FindSource(id, &index)) {
        LOG(WARNING) << "eg-welcome: unknown import source " << id;
        if (finished_) {
          finished_.Run(id, false);
        }
        continue;
      }
      const user_data_importer::SourceProfile& source =
          list_->GetSourceProfileAt(index);
      const uint16_t items = source.services_supported;
      if (!items) {
        if (finished_) {
          finished_.Run(id, false);
        }
        continue;
      }
      current_id_ = std::move(id);
      items_total_ = CountItems(items);
      items_done_ = 0;
      // Why new: the host owns itself and is deleted in NotifyImportEnded().
      auto* host = new BraveExternalProcessImporterHost();
      host_ = host;
      // Why headless: no modal dialog over the welcome page; a locked Chrome
      // profile ends as a failed import and the page says to close Chrome.
      host->set_headless();
      host->set_observer(this);
      host->StartImportSettings(source, profile_, items,
                                new ProfileWriter(profile_));
    }
  }

  void ReportProgress(uint8_t percent) {
    if (progress_ && !current_id_.empty()) {
      progress_.Run(current_id_, percent);
    }
  }

  const raw_ptr<Profile> profile_;
  std::unique_ptr<ImporterList> list_;
  bool list_ready_ = false;
  std::vector<SourcesCallback> waiting_;
  base::circular_deque<std::string> queue_;
  raw_ptr<ExternalProcessImporterHost> host_ = nullptr;
  std::string current_id_;
  int items_total_ = 0;
  int items_done_ = 0;
  ProgressCallback progress_;
  FinishedCallback finished_;
  base::WeakPtrFactory<ChromeProfileImporter> weak_factory_{this};
};

}  // namespace

// static
std::unique_ptr<WelcomeImporter> WelcomeImporter::Create(Profile* profile) {
  const Factory& factory = GetFactory();
  if (factory) {
    return factory.Run(profile);
  }
  return CreateDefaultWelcomeImporter(profile);
}

// static
void WelcomeImporter::SetFactory(Factory factory) {
  GetFactory() = std::move(factory);
}

std::unique_ptr<WelcomeImporter> CreateDefaultWelcomeImporter(
    Profile* profile) {
  return std::make_unique<ChromeProfileImporter>(profile);
}

}  // namespace eg::welcome
