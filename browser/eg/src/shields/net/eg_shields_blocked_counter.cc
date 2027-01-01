// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"

#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace eg::shields {

namespace {

// Lives on the tab once something was blocked there; resets on each new
// primary page so the count always describes what the user sees.
class EgShieldsBlockedCounter
    : public content::WebContentsObserver,
      public content::WebContentsUserData<EgShieldsBlockedCounter> {
 public:
  EgShieldsBlockedCounter(const EgShieldsBlockedCounter&) = delete;
  EgShieldsBlockedCounter& operator=(const EgShieldsBlockedCounter&) = delete;
  ~EgShieldsBlockedCounter() override = default;

  void Increment() { ++count_; }
  int count() const { return count_; }

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override { count_ = 0; }

 private:
  friend class content::WebContentsUserData<EgShieldsBlockedCounter>;

  explicit EgShieldsBlockedCounter(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents),
        content::WebContentsUserData<EgShieldsBlockedCounter>(*web_contents) {
  }

  int count_ = 0;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(EgShieldsBlockedCounter);

}  // namespace

std::optional<int> GetBlockedCount(content::WebContents* web_contents) {
  if (!web_contents || !EgAdblockService::Get()) {
    return std::nullopt;
  }
  const EgShieldsBlockedCounter* counter =
      EgShieldsBlockedCounter::FromWebContents(web_contents);
  return counter ? counter->count() : 0;
}

void RecordBlockedRequest(const content::GlobalRenderFrameHostId& frame_id) {
  content::RenderFrameHost* frame = content::RenderFrameHost::FromID(frame_id);
  if (!frame) {
    return;
  }
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame);
  if (!web_contents) {
    return;
  }
  EgShieldsBlockedCounter::GetOrCreateForWebContents(web_contents)
      ->Increment();
}

}  // namespace eg::shields
