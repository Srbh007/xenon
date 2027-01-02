// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/ui/eg_theme_mode.h"

#include <cstdint>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"

namespace eg {

namespace {

// Why a free function: bound with the Local State pointer, it reads the value
// at call time, so the callback always gets the newest choice.
void NotifyThemeMode(PrefService* local_state,
                     const ThemeModeCallback& on_change) {
  on_change.Run(
      ParseThemeMode(local_state->GetString(pref_names::kThemeMode)));
}

}  // namespace

ThemeMode ParseThemeMode(std::string_view value) {
  if (value == pref_names::kThemeModeLight) {
    return ThemeMode::kLight;
  }
  if (value == pref_names::kThemeModeDark) {
    return ThemeMode::kDark;
  }
  return ThemeMode::kSystem;
}

void WatchThemeMode(PrefChangeRegistrar& registrar,
                    ThemeModeCallback on_change) {
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state || !local_state->FindPreference(pref_names::kThemeMode)) {
    return;
  }
  // Why Unretained: Local State outlives every profile's ThemeService, which
  // owns `registrar`; the registrar drops the observer when it is destroyed.
  base::RepeatingClosure notify =
      base::BindRepeating(&NotifyThemeMode, base::Unretained(local_state),
                          std::move(on_change));
  if (registrar.IsEmpty()) {
    registrar.Init(local_state);
  }
  registrar.Add(pref_names::kThemeMode, notify);
  if (local_state->HasPrefPath(pref_names::kThemeMode)) {
    notify.Run();
  }
}

std::string_view ThemeModeToString(ThemeMode mode) {
  switch (mode) {
    case ThemeMode::kLight:
      return pref_names::kThemeModeLight;
    case ThemeMode::kDark:
      return pref_names::kThemeModeDark;
    case ThemeMode::kSystem:
      return pref_names::kThemeModeSystem;
  }
  return pref_names::kThemeModeSystem;
}

void SaveThemeMode(ThemeMode mode) {
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state || !local_state->FindPreference(pref_names::kThemeMode)) {
    return;
  }
  const std::string_view value = ThemeModeToString(mode);
  // Why compare first: the watchers call SetBrowserColorScheme, which saves
  // back here; an unchanged value ends that loop and keeps "never chosen"
  // (no pref path) when the default is echoed.
  if (local_state->GetString(pref_names::kThemeMode) == value) {
    return;
  }
  local_state->SetString(pref_names::kThemeMode, value);
}

std::optional<SkColor> ParseAccent(std::string_view hex) {
  if (hex.size() != 7 || hex[0] != '#') {
    return std::nullopt;
  }
  // Why check each digit: HexStringToUInt also takes a "0x" or "+" prefix.
  for (char c : hex.substr(1)) {
    if (!base::IsHexDigit(c)) {
      return std::nullopt;
    }
  }
  uint32_t rgb = 0;
  if (!base::HexStringToUInt(hex.substr(1), &rgb)) {
    return std::nullopt;
  }
  return SkColorSetRGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

std::optional<SkColor> GetThemeAccent(const PrefService& profile_prefs) {
  if (!profile_prefs.FindPreference(pref_names::kThemeAccent) ||
      !profile_prefs.HasPrefPath(pref_names::kThemeAccent)) {
    return std::nullopt;
  }
  return ParseAccent(profile_prefs.GetString(pref_names::kThemeAccent));
}

void WatchThemeAccent(PrefChangeRegistrar& registrar,
                      PrefService* profile_prefs,
                      base::RepeatingClosure on_change) {
  if (!profile_prefs ||
      !profile_prefs->FindPreference(pref_names::kThemeAccent)) {
    return;
  }
  if (registrar.IsEmpty()) {
    registrar.Init(profile_prefs);
  }
  registrar.Add(pref_names::kThemeAccent, std::move(on_change));
}

}  // namespace eg
