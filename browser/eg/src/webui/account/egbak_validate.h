// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Field-by-field checks and merges for what a .egbak restore writes (P4-15).
// A file that decrypts is still only as trusted as whoever wrote it, so each
// pref value is checked against architecture section 4.1 / 6.1 before it
// reaches PrefService: bad entries are dropped, the rest kept. Pure
// functions, unit tested.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_VALIDATE_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_VALIDATE_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"

namespace eg::backup {

// Keys inside one eg.profiles.<eg_profile_id> dict (EgProfileMeta).
inline constexpr char kMetaColor[] = "color";
inline constexpr char kMetaGroup[] = "group";
inline constexpr char kMetaIcon[] = "icon";
inline constexpr char kMetaLockWithHello[] = "lock_with_hello";
inline constexpr char kMetaOpenAtStartup[] = "open_at_startup";
inline constexpr char kMetaDefaultSearch[] = "default_search";
// Profile names are cut to this many UTF-16 units.
inline constexpr size_t kMaxProfileNameChars = 100;

// The cleaned value of a backed-up pref, or std::nullopt to skip it. Names
// outside the allow lists (LocalStatePrefNames(), ProfilePrefNames()) are
// always skipped.
std::optional<base::Value> CleanLocalStatePref(std::string_view name,
                                               const base::Value& value);
std::optional<base::Value> CleanProfilePref(std::string_view name,
                                            const base::Value& value);

// eg.profiles: the backup's entries over this PC's, key by key. Why the lock
// rule: a restore may turn a profile's Windows Hello lock on, never off, so
// an old or crafted file can't unlock a profile.
base::DictValue MergeProfileMeta(const base::DictValue& local,
                                 const base::DictValue& restored);

// eg.link_rules: a restored rule replaces this PC's rule with the same id;
// other rules of this PC stay; new ones are added up to 200.
base::ListValue MergeLinkRules(const base::ListValue& local,
                               const base::ListValue& restored);

// eg.shields.sites, keep-stricter: a restored site may only raise
// protection (off < standard < strict) over this PC's entry, never adds
// "off" for a site this PC has no entry for, and the result holds at most
// 5000 sites.
base::DictValue MergeShieldsSites(const base::DictValue& local,
                                  const base::DictValue& restored);

// 0 off, 1 standard, 2 strict; -1 for a value that is not a site setting.
int ShieldsRank(const base::Value& setting);

// True for "#RRGGBB" (hex digits, either case).
bool IsHexColor(std::string_view text);

// A profile name cut to kMaxProfileNameChars without splitting a surrogate
// pair.
std::u16string CapProfileName(std::u16string name);

}  // namespace eg::backup

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_VALIDATE_H_
