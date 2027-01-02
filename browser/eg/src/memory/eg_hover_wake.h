// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon hover-wake (P3-12, DM1): when the mouse rests on a sleeping tab for
// eg.memory.hover_wake_ms (300 ms), the tab starts loading, so it is ready
// by the time it is clicked. Fed by TabHoverCardController. UI thread only.

#ifndef CHROME_BROWSER_EG_MEMORY_EG_HOVER_WAKE_H_
#define CHROME_BROWSER_EG_MEMORY_EG_HOVER_WAKE_H_

namespace content {
class WebContents;
}  // namespace content

namespace eg::memory {

// Called when the tab under the mouse changes; `hovered` is null when the
// mouse leaves the tabs. A pending wake for another tab is cancelled.
void OnTabHoverChanged(content::WebContents* hovered);

}  // namespace eg::memory

#endif  // CHROME_BROWSER_EG_MEMORY_EG_HOVER_WAKE_H_
