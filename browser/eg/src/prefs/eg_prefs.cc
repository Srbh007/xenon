// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/prefs/eg_prefs.h"

#include <utility>

#include "base/json/values_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_registry_simple.h"

namespace eg::pref_names {

namespace {

// Never updated yet: empty sha256, time 0, size 0. The updater fills these in.
base::ListValue DefaultFilterListsValue() {
  base::ListValue lists;
  for (const DefaultFilterList& list : kDefaultFilterLists) {
    lists.Append(base::DictValue()
                     .Set(kFilterListId, list.id)
                     .Set(kFilterListUrl, list.url)
                     .Set(kFilterListEnabled, true)
                     .Set(kFilterListSha256, "")
                     .Set(kFilterListLastUpdated,
                          base::TimeToValue(base::Time()))
                     .Set(kFilterListSizeKb, 0));
  }
  return lists;
}

}  // namespace

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  // Why Local State: profile metadata, link rules and the look are shared by
  // every profile and must be readable before any profile is loaded.
  registry->RegisterDictionaryPref(kProfiles);
  registry->RegisterListPref(kLinkRules);
  registry->RegisterStringPref(kThemeMode, kThemeModeSystem);
  registry->RegisterStringPref(kThemeDensity, kThemeDensityComfortable);
  registry->RegisterStringPref(kThemeRadius, kThemeRadiusNormal);
  registry->RegisterIntegerPref(kThemeFontScale, kThemeFontScaleDefault);
  // Why Local State: one ad-block engine serves every profile (P3-04).
  registry->RegisterListPref(kFilterLists, DefaultFilterListsValue());
  registry->RegisterIntegerPref(kFilterUpdateHours, kFilterUpdateHoursDefault);
  // Why Local State: the RAM budget and the cache caps span all profiles, and
  // the budget runs before any profile is open.
  registry->RegisterIntegerPref(kMemoryBudgetMb, kMemoryBudgetMbDefault);
  registry->RegisterBooleanPref(kMemoryBudgetEnabled, true);
  registry->RegisterIntegerPref(kMemoryIdleSleepMin,
                                kMemoryIdleSleepMinDefault);
  registry->RegisterIntegerPref(kMemoryBatterySleepMin,
                                kMemoryBatterySleepMinDefault);
  registry->RegisterIntegerPref(kMemoryHoverWakeMs, kMemoryHoverWakeMsDefault);
  registry->RegisterBooleanPref(kMemoryNeverSleepPinned, true);
  registry->RegisterIntegerPref(kMemoryProfileCacheMb,
                                kMemoryProfileCacheMbDefault);
  registry->RegisterIntegerPref(kMemoryTotalCacheMb,
                                kMemoryTotalCacheMbDefault);
  // Why Local State: one eg-sync account serves the whole browser
  // (EgAccountService); each profile only picks its data types.
  registry->RegisterStringPref(kSyncServerUrl, kSyncServerUrlDefault);
  registry->RegisterDictionaryPref(kSyncState);
  registry->RegisterStringPref(kUpdateChannel, kUpdateChannelStable);
  // Build 6. L10 memory: awake cap and unfocused-window sleep.
  registry->RegisterIntegerPref(kMemoryAwakeCap, kMemoryAwakeCapDefault);
  registry->RegisterIntegerPref(kMemoryUnfocusedSleepMin,
                                kMemoryUnfocusedSleepMinDefault);
  // L8 import: one-time email backfill for imported profiles.
  registry->RegisterBooleanPref(kImportEmailBackfillDone, false);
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
  registry->RegisterBooleanPref(kShieldsEnabled, true);
  registry->RegisterDictionaryPref(kShieldsSites);
  registry->RegisterBooleanPref(kShieldsCleanLinks, true);
  base::ListValue sync_types;
  sync_types.Append(kSyncTypePasswords);
  sync_types.Append(kSyncTypeBookmarks);
  sync_types.Append(kSyncTypeSettings);
  sync_types.Append(kSyncTypeLinkRules);
  registry->RegisterListPref(kSyncEnabledTypes, std::move(sync_types));
  // Build 6. L2 newtab: shortcut tiles, empty by default.
  registry->RegisterListPref(kNtpShortcuts);
  // L7 google_account: on by default.
  registry->RegisterBooleanPref(kGoogleAccountEnabled, true);
  // L14 shields: per-day blocked counts, empty by default.
  registry->RegisterDictionaryPref(kShieldsDailyBlocked);
  // L9 search: Google default not applied yet.
  registry->RegisterBooleanPref(kSearchGoogleDefaultDone, false);
}

}  // namespace eg::pref_names
