// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) blocked-request count for the address bar Shields row (P5-01)
// and the toolbar Shields pill (B6-D18). The native blocker (P3-06/P3-07)
// counts what it blocks per tab and registers a provider here once
// (eg::shields::InstallBlockedCountProvider). Until it does, the count is
// unknown and the row shows the mode only. Why a callback and not a direct
// call: the UI must not depend on the network path's targets, and this
// target (:blocked_count) has no views deps so the network path can notify
// observers through it without pulling views in.

#ifndef CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_
#define CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_

#include <optional>

#include "base/functional/callback.h"
#include "base/observer_list_types.h"

namespace content {
class WebContents;
}

namespace eg::shields_ui {

// Returns how many requests were blocked on the page `web_contents` shows
// now, or nullopt when the blocker does not know.
using BlockedCountProvider =
    base::RepeatingCallback<std::optional<int>(content::WebContents*)>;

// UI thread only. A null callback removes the provider (tests, shutdown).
void SetBlockedCountProvider(BlockedCountProvider provider);

// UI thread only. nullopt when no provider is set or it has no count.
std::optional<int> GetBlockedCount(content::WebContents* web_contents);

// Told when the count of a tab may have changed (a new block, or a new page
// that starts again from 0). UI thread only.
class BlockedCountObserver : public base::CheckedObserver {
 public:
  virtual void OnBlockedCountChanged(content::WebContents* web_contents) = 0;
};

// UI thread only. The observer must be removed before it is destroyed.
void AddBlockedCountObserver(BlockedCountObserver* observer);
void RemoveBlockedCountObserver(BlockedCountObserver* observer);

// Called by the blocker after it counted a request for `web_contents`. UI
// thread only. Coalesced: observers hear about a tab from a posted task, at
// most once per 250 ms per tab (a page can block hundreds of requests while
// it loads), and never after the tab is gone.
void NotifyBlockedCountChanged(content::WebContents* web_contents);

}  // namespace eg::shields_ui

#endif  // CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_
