// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) command palette (build 6, R8, D17). Ctrl+K opens a small
// browser-modal dialog: a search field over Xenon's pages, the other
// profiles, the open tabs of every window and a few actions (free memory,
// switch profile, Shields for this site, new profile, search engine, theme,
// Settings). Up and Down move the selection, Enter runs the row, Esc closes
// and focus returns to the window. A views dialog, so it costs no renderer
// and no memory while closed.

#ifndef CHROME_BROWSER_EG_PALETTE_EG_COMMAND_PALETTE_H_
#define CHROME_BROWSER_EG_PALETTE_EG_COMMAND_PALETTE_H_

class BrowserWindowInterface;

namespace eg::palette {

// Shows the palette over `browser`'s window. Why BrowserWindowInterface and
// not Browser: browser.h is visible to a few Chromium targets only; the
// caller, browser_command_controller.cc, passes its Browser (a
// BrowserWindowInterface). A palette that is already open is closed first,
// so there is never more than one.
void ShowCommandPalette(BrowserWindowInterface* browser);

}  // namespace eg::palette

#endif  // CHROME_BROWSER_EG_PALETTE_EG_COMMAND_PALETTE_H_
