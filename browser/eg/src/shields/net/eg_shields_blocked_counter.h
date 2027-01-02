// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Counts of requests the Shields proxy (P3-06) blocked or answered with a
// stub. One record feeds two views:
// - per tab, for the address bar Shields row (P5-01): the page the tab shows
//   now; it starts at 0 each time the primary page changes. A blocked
//   top-level navigation counts on the page that replaces it (the error
//   page). Worker requests (no tab) are not counted per tab;
// - per profile since the browser started, in total and per top-level site
//   (serialized origin, the eg.shields.sites key), for chrome://eg-shields
//   (P3-17). Kept in memory only, never written to disk;
// - per profile and local day (B6-D19, eg_shields_daily.h), for the NTP
//   Shields card and chrome://eg-shields: written to the profile pref
//   eg.shields.daily_blocked at most once a minute and at shutdown.
// Each change of a tab's count is told to eg::shields_ui's
// BlockedCountObserver list (the page info row and the toolbar pill).

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "content/public/browser/global_routing_id.h"

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace eg::shields {

// Makes GetBlockedCount below the provider of eg::shields_ui's count
// (SetBlockedCountProvider). Idempotent; MaybeProxyURLLoaderFactory calls it
// each time, so no Chromium file has to. UI thread only.
void InstallBlockedCountProvider();

// True while the ad blocker runs, so the counts below mean something.
bool IsBlockedCountAvailable();

// How many requests were blocked on the page `web_contents` shows now; 0
// when none. nullopt when the ad blocker is not running. Fits
// eg::shields_ui::BlockedCountProvider. UI thread only.
std::optional<int> GetBlockedCount(content::WebContents* web_contents);

// Requests blocked in `profile` since the browser started. UI thread only.
uint32_t GetProfileBlockedTotal(const Profile* profile);

// Requests blocked in `profile` on pages of `site_key` (a serialized origin
// such as "https://news.site.in") since the browser started. UI thread only.
uint32_t GetSiteBlockedCount(const Profile* profile,
                             const std::string& site_key);

// Requests blocked in `profile` on each of the last `days` local days
// (1..8), oldest first, today last; includes counts not written to the
// pref yet. An incognito profile reads its original profile's days. UI
// thread only.
std::vector<uint32_t> GetDailyBlocked(const Profile* profile, int days);

// The sum of GetDailyBlocked(profile, 7). UI thread only.
uint32_t GetWeekBlocked(const Profile* profile);

// Called by the proxy for each blocked or stubbed request. `frame_id` is the
// tab's frame, if any; `site_key` the top-level site. `for_next_page`: a
// top-level navigation was blocked, so the tab's next page gets the count.
// UI thread only.
void RecordBlockedRequest(
    Profile* profile,
    const std::string& site_key,
    const std::optional<content::GlobalRenderFrameHostId>& frame_id,
    bool for_next_page);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_
