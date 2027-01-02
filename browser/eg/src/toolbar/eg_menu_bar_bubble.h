// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon menu bar (B6-D18, design.md section 6): a bubble under the toolbar
// with one horizontal, scrollable row of pills: every Xenon page of the route
// table shown in the menu (eg_routes.h, in_menu), then "Free memory" and the
// light/dark theme switch. The page of the active tab uses the accent fill.
// Left and Right move between pills, Enter opens one, Esc closes the bar.
// Solid colours only: no backdrop blur in native views (B6-D14).

#ifndef CHROME_BROWSER_EG_TOOLBAR_EG_MENU_BAR_BUBBLE_H_
#define CHROME_BROWSER_EG_TOOLBAR_EG_MENU_BAR_BUBBLE_H_

#include "base/functional/callback.h"

class BrowserWindowInterface;

namespace views {
class View;
}

namespace eg::toolbar {

// Opens the menu bar for `browser`, anchored under `anchor` (the toolbar) and
// as wide as it. Closes a menu bar open in any window first, so there is at
// most one. `on_closed` runs once, when this bar closes for any reason.
// Why BrowserWindowInterface and not Browser: browser.h is kept out of reach
// of new targets in 159 (//chrome/browser/ui:browser_header visibility); a
// Browser* converts to it at the call site.
void ShowMenuBarBubble(views::View* anchor,
                       BrowserWindowInterface* browser,
                       base::OnceClosure on_closed = base::OnceClosure());

// Closes the open menu bar. Returns false when none was open.
bool CloseMenuBarBubble();

// True while a menu bar is open.
bool IsMenuBarBubbleShowing();

}  // namespace eg::toolbar

#endif  // CHROME_BROWSER_EG_TOOLBAR_EG_MENU_BAR_BUBBLE_H_
