// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Reads eg.toolbar.buttons (P5-09, F60). See eg_toolbar_buttons.h.

#include "chrome/browser/eg/toolbar/eg_toolbar_buttons.h"

#include <algorithm>

#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"

namespace eg::toolbar {

std::string_view ToolbarButtonName(ToolbarButtonId button) {
  switch (button) {
    case ToolbarButtonId::kRamMeter:
      return kButtonRamMeter;
    case ToolbarButtonId::kShields:
      return kButtonShields;
    case ToolbarButtonId::kProfiles:
      return kButtonProfiles;
    case ToolbarButtonId::kDownloads:
      return kButtonDownloads;
  }
  // Why: every enum value returns above; this only quiets compilers that
  // do not see the switch as exhaustive.
  return kButtonRamMeter;
}

std::optional<ToolbarButtonId> ToolbarButtonFromName(std::string_view name) {
  for (ToolbarButtonId button :
       {ToolbarButtonId::kRamMeter, ToolbarButtonId::kShields,
        ToolbarButtonId::kProfiles, ToolbarButtonId::kDownloads}) {
    if (ToolbarButtonName(button) == name) {
      return button;
    }
  }
  return std::nullopt;
}

bool IsButtonListed(const base::ListValue& buttons, ToolbarButtonId button) {
  const std::string_view want = ToolbarButtonName(button);
  // Why any_of over the raw values: the list is user-editable JSON (Settings
  // writes it), so a non-string entry must be skipped, not trusted.
  return std::ranges::any_of(buttons, [want](const base::Value& entry) {
    const std::string* id = entry.GetIfString();
    return id && *id == want;
  });
}

bool IsToolbarButtonShown(const PrefService* prefs, ToolbarButtonId button) {
  if (!prefs) {
    return true;
  }
  // Why FindPreference first: a test profile or an old build may not have
  // registered the pref; GetList would crash on an unregistered path.
  if (!prefs->FindPreference(eg::pref_names::kToolbarButtons)) {
    return true;
  }
  return IsButtonListed(prefs->GetList(eg::pref_names::kToolbarButtons),
                        button);
}

}  // namespace eg::toolbar
