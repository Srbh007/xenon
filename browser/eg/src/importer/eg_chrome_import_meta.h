// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12): which Xenon profile a Chrome profile was
// imported into. Kept as "imported_from" (the Chrome source_id) in the
// profile's EgProfileMeta dict (Local State eg.profiles.<eg_profile_id>,
// architecture section 4.1), so importing again merges into that profile
// instead of making a second one. Pure logic, no browser services.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_META_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_META_H_

#include <stddef.h>

#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

namespace eg::importer {

// EgProfileMeta key: the Chrome source_id this profile was imported from.
inline constexpr char kImportedFromKey[] = "imported_from";
// EgProfileMeta keys (bool): set once the Chrome bookmarks / history reached
// this profile. A merge skips them then, because Chromium's importer would
// add a second "Google Chrome" folder and the visits again.
inline constexpr char kBookmarksImportedKey[] = "bookmarks_imported";
inline constexpr char kHistoryImportedKey[] = "history_imported";

// Architecture section 4.1 soft cap: the import creates no profile past it.
inline constexpr size_t kMaxProfiles = 50;

// Returns the eg_profile_id among `live_ids` (profiles that exist now) whose
// EgProfileMeta in `profiles_meta` (the eg.profiles dict) has
// imported_from == `source_id`, or an empty string. Why `live_ids`: the meta
// of a deleted profile may linger and must not catch the import.
std::string FindProfileImportedFrom(const base::DictValue& profiles_meta,
                                    std::string_view source_id,
                                    const std::vector<std::string>& live_ids);

// True if the EgProfileMeta of `eg_profile_id` has any imported_from.
bool WasImported(const base::DictValue& profiles_meta,
                 std::string_view eg_profile_id);

// The bool `key` of the EgProfileMeta of `eg_profile_id`; false if missing.
bool GetMetaFlag(const base::DictValue& profiles_meta,
                 std::string_view eg_profile_id,
                 std::string_view key);

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_META_H_
