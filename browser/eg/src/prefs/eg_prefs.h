// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) preferences: profiles, link rules, theme, toolbar (Phase 2),
// memory, Shields and filter lists (Phase 3), sync (Phase 4) and the update
// channel (Phase 5). Names and defaults come from docs/architecture.md
// section 6.1 only; a new pref is added there first.

#ifndef CHROME_BROWSER_EG_PREFS_EG_PREFS_H_
#define CHROME_BROWSER_EG_PREFS_EG_PREFS_H_

#include <string_view>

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
// List of FilterList dicts (architecture section 4.1): id, url (https,
// eg-services only), enabled, sha256, last_updated, size_kb. The default is
// browser/eg/resources/filters/lists.json (kDefaultFilterLists below).
inline constexpr char kFilterLists[] = "eg.filters.lists";
// Hours between filter list updates (a +/- 1 h jitter is added).
inline constexpr char kFilterUpdateHours[] = "eg.filters.update_hours";
// RAM budget in MB for all browser processes together (F44).
inline constexpr char kMemoryBudgetMb[] = "eg.memory.budget_mb";
// Master switch for the RAM budget (tabs sleep when it is passed).
inline constexpr char kMemoryBudgetEnabled[] = "eg.memory.budget_enabled";
// Minutes before an idle background tab sleeps.
inline constexpr char kMemoryIdleSleepMin[] = "eg.memory.idle_sleep_min";
// Minutes before an idle background tab sleeps on battery (DM11).
inline constexpr char kMemoryBatterySleepMin[] = "eg.memory.battery_sleep_min";
// Milliseconds of hover on a sleeping tab before it starts to wake (DM1).
inline constexpr char kMemoryHoverWakeMs[] = "eg.memory.hover_wake_ms";
// Pinned tabs never sleep.
inline constexpr char kMemoryNeverSleepPinned[] =
    "eg.memory.never_sleep_pinned";
// Disk cache cap per profile, in MB (F50).
inline constexpr char kMemoryProfileCacheMb[] = "eg.memory.profile_cache_mb";
// One shared disk cache cap for all profiles together, in MB (F50).
inline constexpr char kMemoryTotalCacheMb[] = "eg.memory.total_cache_mb";
// eg-sync server origin, https only.
inline constexpr char kSyncServerUrl[] = "eg.sync.server_url";
// SyncState dict (architecture section 4.1): account_id, device_id,
// wrapped_kek and refresh_token. The last two are OSCrypt-encrypted, never
// plain text. Owned by EgAccountService.
inline constexpr char kSyncState[] = "eg.sync.state";
// "stable" or "beta".
inline constexpr char kUpdateChannel[] = "eg.update.channel";

// Profile prefs.
// Accent colour as "#RRGGBB".
inline constexpr char kThemeAccent[] = "eg.theme.accent";
// Toolbar button ids, in order.
inline constexpr char kToolbarButtons[] = "eg.toolbar.buttons";
// Master switch for the native ad blocker in this profile.
inline constexpr char kShieldsEnabled[] = "eg.shields.enabled";
// Dict of ShieldsSiteSetting keyed by origin: {mode, updated_at}; mode is
// "standard", "strict" or "off". A missing origin means standard.
inline constexpr char kShieldsSites[] = "eg.shields.sites";
// Strip tracking parameters when a link is copied (DM8).
inline constexpr char kShieldsCleanLinks[] = "eg.shields.clean_links";
// Data types this profile syncs through eg-sync, as strings (kSyncType*).
inline constexpr char kSyncEnabledTypes[] = "eg.sync.enabled_types";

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

inline constexpr char kShieldsModeStandard[] = "standard";
inline constexpr char kShieldsModeStrict[] = "strict";
inline constexpr char kShieldsModeOff[] = "off";

inline constexpr char kUpdateChannelStable[] = "stable";
inline constexpr char kUpdateChannelBeta[] = "beta";

inline constexpr char kSyncTypePasswords[] = "passwords";
inline constexpr char kSyncTypeBookmarks[] = "bookmarks";
inline constexpr char kSyncTypeSettings[] = "settings";
inline constexpr char kSyncTypeLinkRules[] = "link_rules";

// SyncState dict keys (architecture section 4.1).
inline constexpr char kSyncStateAccountId[] = "account_id";
inline constexpr char kSyncStateDeviceId[] = "device_id";
inline constexpr char kSyncStateWrappedKek[] = "wrapped_kek";
inline constexpr char kSyncStateRefreshToken[] = "refresh_token";

// FilterList dict keys (architecture section 4.1).
inline constexpr char kFilterListId[] = "id";
inline constexpr char kFilterListUrl[] = "url";
inline constexpr char kFilterListEnabled[] = "enabled";
inline constexpr char kFilterListSha256[] = "sha256";
inline constexpr char kFilterListLastUpdated[] = "last_updated";
inline constexpr char kFilterListSizeKb[] = "size_kb";

// One default FilterList. Must match browser/eg/resources/filters/lists.json
// (tests/scripts/shields-filters.Tests.ps1 checks it).
struct DefaultFilterList {
  std::string_view id;
  std::string_view url;
};
// The host is the eg-services placeholder (EG_SERVICES_DOMAIN, as in
// core/services-endpoints.patch); the updater keeps only the path and asks
// the current services origin, so lists always come from eg-services.
inline constexpr DefaultFilterList kDefaultFilterLists[] = {
    {"easylist", "https://svc.example.com/filters/easylist.txt"},
    {"easyprivacy", "https://svc.example.com/filters/easyprivacy.txt"},
    {"ublock-filters", "https://svc.example.com/filters/ublock-filters.txt"},
    {"ublock-unbreak", "https://svc.example.com/filters/ublock-unbreak.txt"},
    // P5-03 (F35): EasyList Cookie hides cookie-consent banners.
    {"easylist-cookie",
     "https://svc.example.com/filters/easylist-cookie.txt"},
};

inline constexpr int kFilterUpdateHoursDefault = 24;
inline constexpr int kFilterUpdateHoursMin = 1;
inline constexpr int kFilterUpdateHoursMax = 168;

inline constexpr int kMemoryBudgetMbDefault = 1024;
inline constexpr int kMemoryIdleSleepMinDefault = 15;
inline constexpr int kMemoryBatterySleepMinDefault = 5;
inline constexpr int kMemoryHoverWakeMsDefault = 300;
inline constexpr int kMemoryProfileCacheMbDefault = 40;
inline constexpr int kMemoryTotalCacheMbDefault = 2048;

// The eg-sync placeholder host (EG_SYNC_DOMAIN, architecture section 6.3;
// Q3 domain still open). deploy.sh refuses a *.example.com host, and the
// real origin replaces this once the domain is chosen.
inline constexpr char kSyncServerUrlDefault[] = "https://sync.example.com";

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
