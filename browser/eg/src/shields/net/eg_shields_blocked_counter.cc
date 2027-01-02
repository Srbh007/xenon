// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/numerics/clamped_math.h"
#include "base/supports_user_data.h"
#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "chrome/browser/eg/shields/net/eg_shields_daily.h"
#include "chrome/browser/eg/shields_ui/eg_shields_blocked_count.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"

namespace eg::shields {

namespace {

// Why a cap: the per-site map grows with every site visited in a session;
// past this many sites only the total keeps counting.
constexpr size_t kMaxCountedSites = 5000;

// Key of the per-profile counts in the profile's user data.
const char kProfileCountsKey[] = "eg_shields_blocked_counts";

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
  void IncrementNextPage() { ++next_page_count_; }
  int count() const { return count_; }

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override {
    const bool changed = count_ != next_page_count_;
    count_ = next_page_count_;
    next_page_count_ = 0;
    if (changed) {
      eg::shields_ui::NotifyBlockedCountChanged(web_contents());
    }
  }

 private:
  friend class content::WebContentsUserData<EgShieldsBlockedCounter>;

  explicit EgShieldsBlockedCounter(content::WebContents* web_contents)
      : content::WebContentsObserver(web_contents),
        content::WebContentsUserData<EgShieldsBlockedCounter>(*web_contents) {
  }

  int count_ = 0;
  // Blocked top-level navigations, shown once the error page commits.
  int next_page_count_ = 0;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(EgShieldsBlockedCounter);

// Session counts for one profile (an incognito profile has its own).
struct ProfileCounts : public base::SupportsUserData::Data {
  uint32_t total = 0;
  std::map<std::string, uint32_t> sites;
};

const ProfileCounts* GetProfileCounts(const Profile* profile) {
  if (!profile) {
    return nullptr;
  }
  return static_cast<const ProfileCounts*>(
      profile->GetUserData(kProfileCountsKey));
}

void CountForTab(const content::GlobalRenderFrameHostId& frame_id,
                 bool for_next_page) {
  content::RenderFrameHost* frame = content::RenderFrameHost::FromID(frame_id);
  if (!frame) {
    return;
  }
  content::WebContents* web_contents =
      content::WebContents::FromRenderFrameHost(frame);
  if (!web_contents) {
    return;
  }
  EgShieldsBlockedCounter* counter =
      EgShieldsBlockedCounter::GetOrCreateForWebContents(web_contents);
  if (for_next_page) {
    // Shown once the next page commits (PrimaryPageChanged notifies then).
    counter->IncrementNextPage();
  } else {
    counter->Increment();
    eg::shields_ui::NotifyBlockedCountChanged(web_contents);
  }
}

}  // namespace

void InstallBlockedCountProvider() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  static bool installed = false;
  if (installed) {
    return;
  }
  installed = true;
  eg::shields_ui::SetBlockedCountProvider(
      base::BindRepeating(&GetBlockedCount));
}

bool IsBlockedCountAvailable() {
  return EgAdblockService::Get() != nullptr;
}

std::optional<int> GetBlockedCount(content::WebContents* web_contents) {
  if (!web_contents || !IsBlockedCountAvailable()) {
    return std::nullopt;
  }
  const EgShieldsBlockedCounter* counter =
      EgShieldsBlockedCounter::FromWebContents(web_contents);
  return counter ? counter->count() : 0;
}

uint32_t GetProfileBlockedTotal(const Profile* profile) {
  const ProfileCounts* counts = GetProfileCounts(profile);
  return counts ? counts->total : 0;
}

uint32_t GetSiteBlockedCount(const Profile* profile,
                             const std::string& site_key) {
  const ProfileCounts* counts = GetProfileCounts(profile);
  if (!counts) {
    return 0;
  }
  auto it = counts->sites.find(site_key);
  return it == counts->sites.end() ? 0 : it->second;
}

std::vector<uint32_t> GetDailyBlocked(const Profile* profile, int days) {
  return daily::GetDays(profile, days);
}

uint32_t GetWeekBlocked(const Profile* profile) {
  base::ClampedNumeric<uint32_t> total = 0u;
  for (uint32_t count : daily::GetDays(profile, 7)) {
    total += count;
  }
  return total;
}

void RecordBlockedRequest(
    Profile* profile,
    const std::string& site_key,
    const std::optional<content::GlobalRenderFrameHostId>& frame_id,
    bool for_next_page) {
  if (profile) {
    auto* counts =
        static_cast<ProfileCounts*>(profile->GetUserData(kProfileCountsKey));
    if (!counts) {
      auto owned = std::make_unique<ProfileCounts>();
      counts = owned.get();
      profile->SetUserData(kProfileCountsKey, std::move(owned));
    }
    ++counts->total;
    if (!site_key.empty()) {
      auto it = counts->sites.find(site_key);
      if (it != counts->sites.end()) {
        ++it->second;
      } else if (counts->sites.size() < kMaxCountedSites) {
        counts->sites.emplace(site_key, 1u);
      }
    }
    daily::RecordBlocked(profile);
  }
  if (frame_id) {
    CountForTab(*frame_id, for_next_page);
  }
}

}  // namespace eg::shields
