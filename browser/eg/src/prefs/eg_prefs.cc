// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/prefs/eg_prefs.h"

#include <utility>

#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_registry_simple.h"

namespace eg::pref_names {

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  // Why Local State: profile metadata, link rules and the look are shared by
  // every profile and must be readable before any profile is loaded.
  registry->RegisterDictionaryPref(kProfiles);
  registry->RegisterListPref(kLinkRules);
  registry->RegisterStringPref(kThemeMode, kThemeModeSystem);
  registry->RegisterStringPref(kThemeDensity, kThemeDensityComfortable);
  registry->RegisterStringPref(kThemeRadius, kThemeRadiusNormal);
  registry->RegisterIntegerPref(kThemeFontScale, kThemeFontScaleDefault);
}

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  // Why not syncable: Xenon syncs through eg-sync (eg.sync.enabled_types),
  // never through Chrome Sync flags.
  registry->RegisterStringPref(kThemeAccent, kThemeAccentDefault);
  base::ListValue toolbar_buttons;
  toolbar_buttons.Append("ram_meter");
  toolbar_buttons.Append("shields");
  toolbar_buttons.Append("profiles");
  toolbar_buttons.Append("downloads");
  registry->RegisterListPref(kToolbarButtons, std::move(toolbar_buttons));
}

}  // namespace eg::pref_names
