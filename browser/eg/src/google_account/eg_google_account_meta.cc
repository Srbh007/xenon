// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_google_account_meta.h"

#include <optional>

#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::google_account {

namespace {

const base::DictValue* FindMeta(const PrefService& local_state,
                                std::string_view eg_profile_id) {
  if (eg_profile_id.empty()) {
    return nullptr;
  }
  return local_state.GetDict(pref_names::kProfiles).FindDict(eg_profile_id);
}

std::string StringOrEmpty(const base::DictValue& meta, std::string_view key) {
  const std::string* value = meta.FindString(key);
  return value ? *value : std::string();
}

void SetOrRemove(base::DictValue& meta,
                 std::string_view key,
                 std::string_view value) {
  if (value.empty()) {
    meta.Remove(key);
  } else {
    meta.Set(key, value);
  }
}

}  // namespace

GoogleAccountMeta::GoogleAccountMeta() = default;
GoogleAccountMeta::GoogleAccountMeta(const GoogleAccountMeta&) = default;
GoogleAccountMeta& GoogleAccountMeta::operator=(const GoogleAccountMeta&) =
    default;
GoogleAccountMeta::~GoogleAccountMeta() = default;

GoogleAccountMeta ReadGoogleAccountMeta(const PrefService& local_state,
                                        std::string_view eg_profile_id) {
  GoogleAccountMeta result;
  const base::DictValue* meta = FindMeta(local_state, eg_profile_id);
  if (!meta) {
    return result;
  }
  result.email = StringOrEmpty(*meta, kGoogleEmailKey);
  result.name = StringOrEmpty(*meta, kGoogleNameKey);
  result.given_name = StringOrEmpty(*meta, kGoogleGivenNameKey);
  result.photo_url = StringOrEmpty(*meta, kGooglePhotoUrlKey);
  result.avatar_source = StringOrEmpty(*meta, kAvatarSourceKey);
  const std::optional<double> checked_at =
      meta->FindDouble(kGoogleCheckedAtKey);
  if (checked_at && *checked_at > 0) {
    result.checked_at = base::Time::FromMillisecondsSinceUnixEpoch(*checked_at);
  }
  result.signin_prompted = meta->FindBool(kSigninPromptedKey).value_or(false);
  return result;
}

void WriteGoogleIdentity(PrefService& local_state,
                         std::string_view eg_profile_id,
                         std::string_view email,
                         std::string_view name,
                         std::string_view given_name) {
  if (eg_profile_id.empty() || email.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(&local_state, pref_names::kProfiles);
  base::DictValue* meta = update->EnsureDict(eg_profile_id);
  meta->Set(kGoogleEmailKey, email);
  SetOrRemove(*meta, kGoogleNameKey, name);
  SetOrRemove(*meta, kGoogleGivenNameKey, given_name);
}

std::string GetMetaString(const PrefService& local_state,
                          std::string_view eg_profile_id,
                          std::string_view key) {
  const base::DictValue* meta = FindMeta(local_state, eg_profile_id);
  return meta ? StringOrEmpty(*meta, key) : std::string();
}

void SetMetaString(PrefService& local_state,
                   std::string_view eg_profile_id,
                   std::string_view key,
                   std::string_view value) {
  if (eg_profile_id.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(&local_state, pref_names::kProfiles);
  SetOrRemove(*update->EnsureDict(eg_profile_id), key, value);
}

void SetMetaBool(PrefService& local_state,
                 std::string_view eg_profile_id,
                 std::string_view key,
                 bool value) {
  if (eg_profile_id.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(&local_state, pref_names::kProfiles);
  update->EnsureDict(eg_profile_id)->Set(key, value);
}

void SetCheckedAt(PrefService& local_state,
                  std::string_view eg_profile_id,
                  base::Time time) {
  if (eg_profile_id.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(&local_state, pref_names::kProfiles);
  update->EnsureDict(eg_profile_id)
      ->Set(kGoogleCheckedAtKey,
            time.InMillisecondsFSinceUnixEpochIgnoringNull());
}

}  // namespace eg::google_account
