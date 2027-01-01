// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// ThemeSettings (architecture section 4.1): the eg.theme.* and
// eg.toolbar.buttons prefs as one value, with the checks that keep a bad
// value from the Settings page out of the prefs.

#ifndef CHROME_BROWSER_EG_SETTINGS_EG_THEME_SETTINGS_H_
#define CHROME_BROWSER_EG_SETTINGS_EG_THEME_SETTINGS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "base/values.h"

class PrefService;

namespace eg {

// Keys of the dict the Settings page sends and receives (eg_browser_proxy.ts).
inline constexpr char kThemeKeyMode[] = "mode";
inline constexpr char kThemeKeyAccent[] = "accent";
inline constexpr char kThemeKeyDensity[] = "density";
inline constexpr char kThemeKeyRadius[] = "radius";
inline constexpr char kThemeKeyFontScale[] = "fontScale";
inline constexpr char kThemeKeyToolbarButtons[] = "toolbarButtons";

// Caps that keep a toolbar list small enough for one row. The font scale
// limits are eg::pref_names::kThemeFontScaleMin/Max.
inline constexpr size_t kToolbarButtonsMax = 16;
inline constexpr size_t kToolbarButtonIdMaxLength = 32;

struct ThemeSettings {
  ThemeSettings();
  ThemeSettings(const ThemeSettings&);
  ThemeSettings& operator=(const ThemeSettings&);
  ~ThemeSettings();

  // Pref strings: "system", "light", "dark".
  std::string mode;
  // "#RRGGBB" (lower case once parsed).
  std::string accent;
  // "comfortable" or "compact".
  std::string density;
  // "normal", "sharp" or "round".
  std::string radius;
  int font_scale = 100;
  // Toolbar button ids, in order.
  std::vector<std::string> toolbar_buttons;
};

// Parses and checks a dict from the page. nullopt if any key is missing, has
// the wrong type or is out of range, so nothing is half saved.
std::optional<ThemeSettings> ThemeSettingsFromDict(const base::DictValue& dict);

// The dict the page reads.
base::DictValue ThemeSettingsToDict(const ThemeSettings& settings);

// Reads the prefs: mode, density, radius and font scale from Local State,
// accent and toolbar buttons from `profile_prefs`.
ThemeSettings ReadThemeSettings(const PrefService& local_state,
                                const PrefService& profile_prefs);

// Writes every pref whose value differs from what is stored.
void WriteThemeSettings(const ThemeSettings& settings,
                        PrefService& local_state,
                        PrefService& profile_prefs);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_SETTINGS_EG_THEME_SETTINGS_H_
