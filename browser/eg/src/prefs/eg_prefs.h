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
// List of FilterList dicts (architecture section 4.1): id, url (a path on
// eg-services, such as /filters/easylist.txt), enabled, sha256, last_updated, size_kb. The default is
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
// Build 6 (docs/waves/build-6.md "Prefs").
// L10 memory: most tabs kept awake at once, 2 to 30 (read by EgMemoryPolicy,
// the memory page and lazy restore).
inline constexpr char kMemoryAwakeCap[] = "eg.memory.awake_cap";
// L10 memory: minutes before a tab in an unfocused window sleeps, 1 to 60
// (read by EgMemoryPolicy).
inline constexpr char kMemoryUnfocusedSleepMin[] =
    "eg.memory.unfocused_sleep_min";
// L8 import: true once imported profiles got their Chrome email backfilled
// (read by the profile import code at startup).
inline constexpr char kImportEmailBackfillDone[] =
    "eg.import.email_backfill_done";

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
// Build 6 (docs/waves/build-6.md "Prefs").
// L2 newtab: list of {title (at most 100 chars), url} shortcut tiles, at most
// kNtpShortcutsMax (read by the chrome://eg-newtab handler).
inline constexpr char kNtpShortcuts[] = "eg.ntp.shortcuts";
// L7 google_account: Google identity and photo lookups on for this profile
// (read by EgGoogleAccountService and the account page).
inline constexpr char kGoogleAccountEnabled[] = "eg.google_account.enabled";
// L14 shields: dict "YYYY-MM-DD" -> blocked request count, 8 days kept (read
// by the blocked counter, the Shields page and the new tab page).
inline constexpr char kShieldsDailyBlocked[] = "eg.shields.daily_blocked";
// L9 search: true once Google was made the default search engine one time
// (read by the search default hook; the user may change it afterwards).
inline constexpr char kSearchGoogleDefaultDone[] =
    "eg.search.google_default_done";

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
// Paths only, no host: the updater joins each with the current eg-services
// origin at run time, so lists always come from eg-services. With no usable
// origin (empty until the domain, Q3) no request is sent and the bundled
// lists keep blocking.
inline constexpr DefaultFilterList kDefaultFilterLists[] = {
    {"easylist", "/filters/easylist.txt"},
    {"easyprivacy", "/filters/easyprivacy.txt"},
    {"ublock-filters", "/filters/ublock-filters.txt"},
    {"ublock-unbreak", "/filters/ublock-unbreak.txt"},
    // P5-03 (F35): EasyList Cookie hides cookie-consent banners.
    {"easylist-cookie", "/filters/easylist-cookie.txt"},
};

inline constexpr int kFilterUpdateHoursDefault = 24;
inline constexpr int kFilterUpdateHoursMin = 1;
inline constexpr int kFilterUpdateHoursMax = 168;

// Build 6: 750 MB, 5 min and 2 min (were 1024, 15 and 5) for the 5 profiles,
// 60 tabs under 800 MB target.
inline constexpr int kMemoryBudgetMbDefault = 750;
inline constexpr int kMemoryIdleSleepMinDefault = 5;
inline constexpr int kMemoryBatterySleepMinDefault = 2;
inline constexpr int kMemoryHoverWakeMsDefault = 300;
inline constexpr int kMemoryProfileCacheMbDefault = 40;
inline constexpr int kMemoryTotalCacheMbDefault = 2048;
// Build 6 (L10): awake tab cap and unfocused-window sleep.
inline constexpr int kMemoryAwakeCapDefault = 6;
inline constexpr int kMemoryAwakeCapMin = 2;
inline constexpr int kMemoryAwakeCapMax = 30;
inline constexpr int kMemoryUnfocusedSleepMinDefault = 2;
// Build 6 (L2): most shortcut tiles on the new tab page.
inline constexpr int kNtpShortcutsMax = 12;

// Empty until the eg-sync domain is chosen (Q3). An empty URL means "Sync
// server not set up": the account page says so and nothing is sent.
inline constexpr char kSyncServerUrlDefault[] = "";

inline constexpr int kThemeFontScaleMin = 90;
inline constexpr int kThemeFontScaleMax = 130;
inline constexpr int kThemeFontScaleDefault = 100;

// design/tokens.json color.light.accent; eg_color_tokens.h kLightAccent.
inline constexpr char kThemeAccentDefault[] = "#7C3AED";

// Called from RegisterLocalState() in chrome/browser/prefs/browser_prefs.cc.
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// Called from RegisterProfilePrefs() in chrome/browser/prefs/browser_prefs.cc.
void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

}  // namespace eg::pref_names

#endif  // CHROME_BROWSER_EG_PREFS_EG_PREFS_H_
