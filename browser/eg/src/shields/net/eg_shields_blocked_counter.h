// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Per-tab count of requests the Shields proxy (P3-06) blocked or answered
// with a stub, for the address bar Shields row (P5-01). The count belongs to
// the page the tab shows now: it starts at 0 each time the primary page
// changes. A blocked top-level navigation is not counted (its error page
// starts a new page). Requests from workers, which have no tab, are not
// counted either.

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_

#include <optional>

#include "content/public/browser/global_routing_id.h"

namespace content {
class WebContents;
}  // namespace content

namespace eg::shields {

// How many requests were blocked on the page `web_contents` shows now; 0
// when none. nullopt when the ad blocker is not running (no engine). Fits
// eg::shields_ui::BlockedCountProvider. UI thread only.
std::optional<int> GetBlockedCount(content::WebContents* web_contents);

// Called by the proxy when it blocks or stubs a request made for the frame
// `frame_id`. Does nothing when the frame or its tab is gone. UI thread only.
void RecordBlockedRequest(const content::GlobalRenderFrameHostId& frame_id);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_BLOCKED_COUNTER_H_
