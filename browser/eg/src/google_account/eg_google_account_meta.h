// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Google account fields of a profile's EgProfileMeta (Local State
// eg.profiles.<eg_profile_id>, B6-D10/D11): the email, name and photo URL the
// profile's Google account shows, where its avatar came from and whether the
// one-time sign-in tab was opened. Pure prefs code, no browser services, so
// the importer, the pages and the unit test can use it.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_META_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_META_H_

#include <string>
#include <string_view>

#include "base/time/time.h"

class PrefService;

namespace eg::google_account {

// EgProfileMeta keys (build-6.md "EgProfileMeta keys").
inline constexpr char kGoogleEmailKey[] = "google_email";
inline constexpr char kGoogleNameKey[] = "google_name";
inline constexpr char kGoogleGivenNameKey[] = "google_given_name";
inline constexpr char kGooglePhotoUrlKey[] = "google_photo_url";
// Double, milliseconds since the Unix epoch.
inline constexpr char kGoogleCheckedAtKey[] = "google_checked_at";
// "google", "user" or absent.
inline constexpr char kAvatarSourceKey[] = "avatar_source";
inline constexpr char kSigninPromptedKey[] = "signin_prompted";
// Lower-case hex SHA-256 of the PNG bytes of the last avatar Xenon set from
// the Google account. Why: after a restart it tells our own photo from one
// the user picked (B6-D10 "never replaces an avatar the user picked").
inline constexpr char kGoogleAvatarSha256Key[] = "google_avatar_sha256";

// Written by the Chrome import (eg::importer::kImportedFromKey in
// chrome/browser/eg/importer/eg_chrome_import_meta.h); read here as a plain
// key so this target does not depend on the importer.
inline constexpr char kImportedFromKey[] = "imported_from";

inline constexpr char kAvatarSourceGoogle[] = "google";
inline constexpr char kAvatarSourceUser[] = "user";

struct GoogleAccountMeta {
  GoogleAccountMeta();
  GoogleAccountMeta(const GoogleAccountMeta&);
  GoogleAccountMeta& operator=(const GoogleAccountMeta&);
  ~GoogleAccountMeta();

  std::string email, name, given_name, photo_url, avatar_source;
  // Null when never checked.
  base::Time checked_at;
  bool signin_prompted = false;
};

// The Google fields of `eg_profile_id`; empty fields when the id or its dict
// is missing.
GoogleAccountMeta ReadGoogleAccountMeta(const PrefService& local_state,
                                        std::string_view eg_profile_id);

// Writes email/name only when `email` is not empty; keeps the other keys.
// An empty `name` or `given_name` removes that key (the account has none).
void WriteGoogleIdentity(PrefService& local_state,
                         std::string_view eg_profile_id,
                         std::string_view email,
                         std::string_view name,
                         std::string_view given_name);

// The string `key` of the EgProfileMeta of `eg_profile_id`, or "".
std::string GetMetaString(const PrefService& local_state,
                          std::string_view eg_profile_id,
                          std::string_view key);

// Sets (or, for an empty `value`, removes) the string `key`. Creates the
// profile's dict when needed. No-op for an empty `eg_profile_id`.
void SetMetaString(PrefService& local_state,
                   std::string_view eg_profile_id,
                   std::string_view key,
                   std::string_view value);

// Sets the bool `key`. No-op for an empty `eg_profile_id`.
void SetMetaBool(PrefService& local_state,
                 std::string_view eg_profile_id,
                 std::string_view key,
                 bool value);

// Stores `time` under kGoogleCheckedAtKey as ms since the Unix epoch.
void SetCheckedAt(PrefService& local_state,
                  std::string_view eg_profile_id,
                  base::Time time);

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_META_H_
