// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon toolbar layout (P5-09, F60): the profile pref eg.toolbar.buttons
// lists the optional toolbar buttons to show (architecture section 6.1:
// default [ram_meter, shields, profiles, downloads]). A button missing from
// the list is hidden. Each button's owner asks IsToolbarButtonShown().

#ifndef CHROME_BROWSER_EG_TOOLBAR_EG_TOOLBAR_BUTTONS_H_
#define CHROME_BROWSER_EG_TOOLBAR_EG_TOOLBAR_BUTTONS_H_

#include <optional>
#include <string_view>

#include "base/values.h"

class PrefService;

namespace eg::toolbar {

// The ids stored in eg.toolbar.buttons.
inline constexpr char kButtonRamMeter[] = "ram_meter";
inline constexpr char kButtonShields[] = "shields";
inline constexpr char kButtonProfiles[] = "profiles";
inline constexpr char kButtonDownloads[] = "downloads";

enum class ToolbarButtonId {
  kRamMeter,
  kShields,
  kProfiles,
  kDownloads,
};

// The pref id of `button`.
std::string_view ToolbarButtonName(ToolbarButtonId button);

// The button a pref id names, or nullopt for an unknown id.
std::optional<ToolbarButtonId> ToolbarButtonFromName(std::string_view name);

// True if `buttons` (the eg.toolbar.buttons value) lists `button`. Entries
// that are not strings, and unknown ids, are ignored.
bool IsButtonListed(const base::ListValue& buttons, ToolbarButtonId button);

// True if `button` should show in a window of the profile that owns `prefs`.
// Null `prefs` (no profile yet) means shown, as the default list shows all.
bool IsToolbarButtonShown(const PrefService* prefs, ToolbarButtonId button);

}  // namespace eg::toolbar

#endif  // CHROME_BROWSER_EG_TOOLBAR_EG_TOOLBAR_BUTTONS_H_
