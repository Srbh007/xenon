// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) blocked-request count for the address bar Shields row (P5-01).
// The native blocker (P3-06/P3-07) counts what it blocks per tab and
// registers a provider here once at startup. Until it does, the count is
// unknown and the row shows the mode only. Why a callback and not a direct
// call: the UI must not depend on the network path's targets, and the
// blocker lands in its own branch.

#ifndef CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_
#define CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_

#include <optional>

#include "base/functional/callback.h"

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

}  // namespace eg::shields_ui

#endif  // CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BLOCKED_COUNT_H_
