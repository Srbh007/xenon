// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon light, dark or "Match Windows" switch (Local State eg.theme.mode) and
// the profile's accent colour (profile pref eg.theme.accent).
// Purpose: one browser-wide mode drives every profile's colour scheme, and
// each profile's accent reaches the native colours. ThemeService::Init()
// subscribes through WatchThemeMode() and WatchThemeAccent(); ThemeService's
// colour provider key carries the accent (ColorProviderKey::eg_accent) to the
// colour mixer (eg_color_mixer.cc).
// Why no ThemeService type here: //chrome/browser/themes depends on this
// target, so it must not depend back on themes.

#ifndef CHROME_BROWSER_EG_UI_EG_THEME_MODE_H_
#define CHROME_BROWSER_EG_UI_EG_THEME_MODE_H_

#include <optional>
#include <string_view>

#include "base/functional/callback.h"
#include "third_party/skia/include/core/SkColor.h"

class PrefChangeRegistrar;
class PrefService;

namespace eg {

enum class ThemeMode {
  kSystem,  // Match Windows (the default, architecture 6.1).
  kLight,
  kDark,
};

// "light" and "dark" map to their modes; anything else, including an empty
// or unknown value, is kSystem, so a bad pref never locks a theme.
ThemeMode ParseThemeMode(std::string_view value);

using ThemeModeCallback = base::RepeatingCallback<void(ThemeMode)>;

// Runs `on_change` after every change of eg.theme.mode, for as long as
// `registrar` lives, and once now when the user has chosen a mode (so a
// profile that loads later matches the others). Why not when the pref was
// never set: Chromium's own per-profile scheme then stays as it is. Does
// nothing when there is no Local State or the pref is not registered (tests).
void WatchThemeMode(PrefChangeRegistrar& registrar,
                    ThemeModeCallback on_change);

// The pref value for `mode` ("light", "dark" or "system").
std::string_view ThemeModeToString(ThemeMode mode);

// Writes `mode` to eg.theme.mode when it differs, so a mode picked in
// Chromium's own Appearance page or Customize Chrome (both call
// ThemeService::SetBrowserColorScheme) reaches every other profile. Does
// nothing when there is no Local State or the pref is not registered.
void SaveThemeMode(ThemeMode mode);

// "#RRGGBB" (case-insensitive) to a colour; nullopt for anything else.
std::optional<SkColor> ParseAccent(std::string_view hex);

// The accent the user chose for this profile (eg.theme.accent), or nullopt
// when they never chose one (the token accent applies; the pref default is
// not used, so the tokens stay the one source of the default look) or the
// value is malformed.
std::optional<SkColor> GetThemeAccent(const PrefService& profile_prefs);

// Runs `on_change` after every change of eg.theme.accent in `profile_prefs`,
// for as long as `registrar` lives. Does nothing when the pref is not
// registered (tests).
void WatchThemeAccent(PrefChangeRegistrar& registrar,
                      PrefService* profile_prefs,
                      base::RepeatingClosure on_change);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_UI_EG_THEME_MODE_H_
