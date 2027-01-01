// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) quick profile switcher (P2-17, DM2, F17). Ctrl+Shift+M opens a
// small browser-modal dialog: a search field over the profile list (name and
// EgProfileMeta colour). Up and Down move the selection, Enter opens or
// focuses that profile's window, Esc closes and focus returns to the window.

#ifndef CHROME_BROWSER_EG_SWITCHER_EG_QUICK_SWITCHER_H_
#define CHROME_BROWSER_EG_SWITCHER_EG_QUICK_SWITCHER_H_

#include "ui/gfx/native_ui_types.h"

class Profile;

namespace eg::switcher {

// Shows the switcher over `parent`, the window of `profile` (the profile is
// marked "This window" in the list). Why these two and not a Browser: the
// caller is browser_command_controller.cc, and this target may not depend
// on the browser UI targets (they depend on it). A switcher that is already
// open is closed first, so there is never more than one.
void ShowQuickProfileSwitcher(gfx::NativeWindow parent, Profile* profile);

}  // namespace eg::switcher

#endif  // CHROME_BROWSER_EG_SWITCHER_EG_QUICK_SWITCHER_H_
