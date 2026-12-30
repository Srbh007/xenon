// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) preferences for Phase 2: profiles, link rules, theme, toolbar.
// Names and defaults come from docs/architecture.md section 6.1 only; a new
// pref is added there first. Later phases add their prefs here too.

#ifndef CHROME_BROWSER_EG_PREFS_EG_PREFS_H_
#define CHROME_BROWSER_EG_PREFS_EG_PREFS_H_

class PrefRegistrySimple;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace eg::pref_names {

// Local State.
// Dict keyed by eg_profile_id: one EgProfileMeta dict per profile (colour,
// group, icon, lock_with_hello, open_at_startup, default_search). Keyed by
// the id, never by the profile folder, so a restore can match profiles.
inline constexpr char kProfiles[] = "eg.profiles";
// List of LinkRule dicts (id, pattern, eg_profile_id, enabled, created_at).
inline constexpr char kLinkRules[] = "eg.link_rules";
// "light", "dark" or "system".
inline constexpr char kThemeMode[] = "eg.theme.mode";
// "compact" or "comfortable".
inline constexpr char kThemeDensity[] = "eg.theme.density";
// "sharp", "normal" or "round".
inline constexpr char kThemeRadius[] = "eg.theme.radius";
// Percent, 90 to 130.
inline constexpr char kThemeFontScale[] = "eg.theme.font_scale";

// Profile prefs.
// Accent colour as "#RRGGBB".
inline constexpr char kThemeAccent[] = "eg.theme.accent";
// Toolbar button ids, in order.
inline constexpr char kToolbarButtons[] = "eg.toolbar.buttons";

// Enum values, stored as strings so the EG pages and Local State stay
// readable and a future value never shifts an old one.
inline constexpr char kThemeModeLight[] = "light";
inline constexpr char kThemeModeDark[] = "dark";
inline constexpr char kThemeModeSystem[] = "system";
inline constexpr char kThemeDensityCompact[] = "compact";
inline constexpr char kThemeDensityComfortable[] = "comfortable";
inline constexpr char kThemeRadiusSharp[] = "sharp";
inline constexpr char kThemeRadiusNormal[] = "normal";
inline constexpr char kThemeRadiusRound[] = "round";

inline constexpr int kThemeFontScaleMin = 90;
inline constexpr int kThemeFontScaleMax = 130;
inline constexpr int kThemeFontScaleDefault = 100;

// design/tokens.json color.light.accent; eg_color_tokens.h kLightAccent.
inline constexpr char kThemeAccentDefault[] = "#0E7C66";

// Called from RegisterLocalState() in chrome/browser/prefs/browser_prefs.cc.
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// Called from RegisterProfilePrefs() in chrome/browser/prefs/browser_prefs.cc.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

}  // namespace eg::pref_names

#endif  // CHROME_BROWSER_EG_PREFS_EG_PREFS_H_
