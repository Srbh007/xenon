// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/sync/eg_sync_restore.h"

#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::sync {

namespace {

using Result = EgAccountService::Result;
using Vault = EgAccountService::Vault;

// architecture section 4.1: at most 50 profiles (soft cap).
constexpr size_t kMaxRestoredProfiles = 50;

// Gives the profile at `profile` the vault's uuid as its eg_profile_id.
// Why Local State directly: ProfileAttributesEntry reads it live, and only
// profile-id.patch's Initialize() sets it (when missing or malformed).
void SetEgProfileId(Profile* profile, const std::string& uuid) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  PrefService* local_state = g_browser_process->local_state();
  if (!profile || !profile_manager || !local_state) {
    return;
  }
  const std::string key =
      profile_manager->GetProfileAttributesStorage().StorageKeyFromProfilePath(
          profile->GetPath());
  ScopedDictPrefUpdate update(local_state, prefs::kProfileAttributes);
  if (base::DictValue* entry = update->FindDict(key)) {
    entry->Set(ProfileAttributesEntry::kEgProfileIdKey, uuid);
  }
}

// Creates the profiles one after another, then ends the restore.
class RestoreRun {
 public:
  RestoreRun(std::vector<Vault> vaults, RestoreCallback callback)
      : vaults_(std::move(vaults)), callback_(std::move(callback)) {}

  static void Next(std::unique_ptr<RestoreRun> run) {
    if (run->next_ >= run->vaults_.size()) {
      if (EgAccountService* account = EgAccountService::Get()) {
        account->SetRestoring(false);
      }
      const int restored = run->restored_;
      std::move(run->callback_).Run(Result(), restored);
      return;
    }
    const Vault& vault = run->vaults_[run->next_++];
    const std::string uuid = vault.uuid;
    const std::u16string name = base::UTF8ToUTF16(vault.name);
    ProfileManager::CreateMultiProfileAsync(
        name, /*icon_index=*/0, /*is_hidden=*/false,
        base::BindOnce(
            [](std::unique_ptr<RestoreRun> run, std::string uuid,
               Profile* profile) {
              if (profile) {
                SetEgProfileId(profile, uuid);
                ++run->restored_;
              }
              Next(std::move(run));
            },
            std::move(run), uuid),
        // Why also at creation: the earlier the id is right, the less other
        // EG code keys anything under the temporary one.
        base::BindOnce(
            [](std::string uuid, Profile* profile) {
              SetEgProfileId(profile, uuid);
            },
            uuid));
  }

 private:
  std::vector<Vault> vaults_;
  RestoreCallback callback_;
  size_t next_ = 0;
  int restored_ = 0;
};

}  // namespace

void RestoreMissingProfiles(RestoreCallback callback) {
  EgAccountService* account = EgAccountService::Get();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!account || !profile_manager || !account->IsSignedIn()) {
    Result result;
    result.error = EgAccountService::Error::kNotSignedIn;
    std::move(callback).Run(result, 0);
    return;
  }
  account->ListVaults(base::BindOnce(
      [](RestoreCallback callback, Result result, std::vector<Vault> vaults) {
        EgAccountService* account = EgAccountService::Get();
        ProfileManager* profile_manager = g_browser_process->profile_manager();
        if (!result.ok() || !account || !profile_manager) {
          std::move(callback).Run(result, 0);
          return;
        }
        std::set<std::string> local_ids;
        for (ProfileAttributesEntry* entry :
             profile_manager->GetProfileAttributesStorage()
                 .GetAllProfilesAttributes()) {
          local_ids.insert(entry->GetEgProfileId());
        }
        std::vector<Vault> missing;
        for (Vault& vault : vaults) {
          // Only well-formed ids: this string becomes a profile's id.
          if (base::Uuid::ParseLowercase(vault.uuid).is_valid() &&
              !local_ids.contains(vault.uuid) &&
              local_ids.size() + missing.size() < kMaxRestoredProfiles) {
            missing.push_back(std::move(vault));
          }
        }
        if (missing.empty()) {
          std::move(callback).Run(result, 0);
          return;
        }
        account->SetRestoring(true);
        RestoreRun::Next(std::make_unique<RestoreRun>(std::move(missing),
                                                      std::move(callback)));
      },
      std::move(callback)));
}

}  // namespace eg::sync
