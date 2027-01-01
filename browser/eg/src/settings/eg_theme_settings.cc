// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/settings/eg_theme_settings.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

#include "base/strings/string_util.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"

namespace eg {

namespace {

namespace pn = ::eg::pref_names;

bool IsOneOf(std::string_view value,
             std::initializer_list<std::string_view> allowed) {
  return std::ranges::find(allowed, value) != allowed.end();
}

// Why not ParseProfileColor (eg/profiles): that target pulls in the profile
// manager; this check needs only the "#RRGGBB" shape.
bool IsHexColor(std::string_view hex) {
  return hex.size() == 7 && hex[0] == '#' &&
         std::ranges::all_of(hex.substr(1),
                             [](char c) { return base::IsHexDigit(c); });
}

// Lower-case letters, digits and "_" only, so an id is safe to use as a
// view name and in logs.
bool IsToolbarButtonId(std::string_view id) {
  return !id.empty() && id.size() <= kToolbarButtonIdMaxLength &&
         std::ranges::all_of(id, [](char c) {
           return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '_';
         });
}

}  // namespace

ThemeSettings::ThemeSettings() = default;
ThemeSettings::ThemeSettings(const ThemeSettings&) = default;
ThemeSettings& ThemeSettings::operator=(const ThemeSettings&) = default;
ThemeSettings::~ThemeSettings() = default;

std::optional<ThemeSettings> ThemeSettingsFromDict(const base::DictValue& dict) {
  const std::string* mode = dict.FindString(kThemeKeyMode);
  const std::string* accent = dict.FindString(kThemeKeyAccent);
  const std::string* density = dict.FindString(kThemeKeyDensity);
  const std::string* radius = dict.FindString(kThemeKeyRadius);
  std::optional<int> font_scale = dict.FindInt(kThemeKeyFontScale);
  const base::ListValue* buttons = dict.FindList(kThemeKeyToolbarButtons);
  if (!mode || !accent || !density || !radius || !font_scale || !buttons) {
    return std::nullopt;
  }
  if (!IsOneOf(*mode, {pn::kThemeModeSystem, pn::kThemeModeLight,
                       pn::kThemeModeDark}) ||
      !IsOneOf(*density, {pn::kThemeDensityComfortable,
                          pn::kThemeDensityCompact}) ||
      !IsOneOf(*radius, {pn::kThemeRadiusNormal, pn::kThemeRadiusSharp,
                         pn::kThemeRadiusRound}) ||
      !IsHexColor(*accent) || *font_scale < pn::kThemeFontScaleMin ||
      *font_scale > pn::kThemeFontScaleMax ||
      buttons->size() > kToolbarButtonsMax) {
    return std::nullopt;
  }
  ThemeSettings settings;
  for (const base::Value& button : *buttons) {
    const std::string* id = button.GetIfString();
    // Why reject duplicates: the toolbar shows each button once; a repeated
    // id would make the saved order ambiguous.
    if (!id || !IsToolbarButtonId(*id) ||
        std::ranges::find(settings.toolbar_buttons, *id) !=
            settings.toolbar_buttons.end()) {
      return std::nullopt;
    }
    settings.toolbar_buttons.push_back(*id);
  }
  settings.mode = *mode;
  settings.accent = base::ToLowerASCII(*accent);
  settings.density = *density;
  settings.radius = *radius;
  settings.font_scale = *font_scale;
  return settings;
}

base::DictValue ThemeSettingsToDict(const ThemeSettings& settings) {
  base::ListValue buttons;
  for (const std::string& id : settings.toolbar_buttons) {
    buttons.Append(id);
  }
  return base::DictValue()
      .Set(kThemeKeyMode, settings.mode)
      .Set(kThemeKeyAccent, settings.accent)
      .Set(kThemeKeyDensity, settings.density)
      .Set(kThemeKeyRadius, settings.radius)
      .Set(kThemeKeyFontScale, settings.font_scale)
      .Set(kThemeKeyToolbarButtons, std::move(buttons));
}

ThemeSettings ReadThemeSettings(const PrefService& local_state,
                                const PrefService& profile_prefs) {
  ThemeSettings settings;
  settings.mode = local_state.GetString(pn::kThemeMode);
  settings.density = local_state.GetString(pn::kThemeDensity);
  settings.radius = local_state.GetString(pn::kThemeRadius);
  settings.font_scale = local_state.GetInteger(pn::kThemeFontScale);
  settings.accent = profile_prefs.GetString(pn::kThemeAccent);
  for (const base::Value& button :
       profile_prefs.GetList(pn::kToolbarButtons)) {
    // Why skip, not fail: a hand-edited pref must not hide the whole page.
    if (const std::string* id = button.GetIfString()) {
      settings.toolbar_buttons.push_back(*id);
    }
  }
  return settings;
}

void WriteThemeSettings(const ThemeSettings& settings,
                        PrefService& local_state,
                        PrefService& profile_prefs) {
  // Why compare first: every write notifies each observer (toolbar, pages,
  // other Settings windows); an unchanged value should not.
  auto set_string = [](PrefService& prefs, const char* name,
                       const std::string& value) {
    if (prefs.GetString(name) != value) {
      prefs.SetString(name, value);
    }
  };
  set_string(local_state, pn::kThemeMode, settings.mode);
  set_string(local_state, pn::kThemeDensity, settings.density);
  set_string(local_state, pn::kThemeRadius, settings.radius);
  if (local_state.GetInteger(pn::kThemeFontScale) != settings.font_scale) {
    local_state.SetInteger(pn::kThemeFontScale, settings.font_scale);
  }
  set_string(profile_prefs, pn::kThemeAccent, settings.accent);
  base::ListValue buttons;
  for (const std::string& id : settings.toolbar_buttons) {
    buttons.Append(id);
  }
  if (profile_prefs.GetList(pn::kToolbarButtons) != buttons) {
    profile_prefs.SetList(pn::kToolbarButtons, std::move(buttons));
  }
}

}  // namespace eg
