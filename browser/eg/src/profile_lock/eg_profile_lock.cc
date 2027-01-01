// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_lock.h"

#include <set>
#include <string>

#include "base/no_destructor.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profile_lock/eg_profile_lock_meta.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::profile_lock {

namespace {

// Profile folders whose unlock prompt the user just passed. UI thread only.
std::set<base::FilePath>& UnlockGrants() {
  static base::NoDestructor<std::set<base::FilePath>> grants;
  return *grants;
}

// The eg_profile_id of a regular profile, or empty. Why regular only: guest,
// incognito and the system profile have no EgProfileMeta and are never
// locked.
std::string GetEgProfileId(const Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || profile->IsGuestSession() ||
      profile->IsSystemProfile() || !g_browser_process ||
      !g_browser_process->profile_manager()) {
    return std::string();
  }
  const ProfileAttributesEntry* const entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  return entry ? entry->GetEgProfileId() : std::string();
}

bool HasBrowsers(Profile* profile) {
  ProfileBrowserCollection* const collection =
      profile ? ProfileBrowserCollection::GetForProfile(profile) : nullptr;
  return collection && !collection->IsEmpty();
}

}  // namespace

bool IsLockedWithHello(const Profile* profile) {
  const std::string id = GetEgProfileId(profile);
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (id.empty() || !local_state) {
    return false;
  }
  return IsLockedInMeta(local_state->GetDict(pref_names::kProfiles), id);
}

bool SetLockedWithHello(const Profile* profile, bool locked) {
  const std::string id = GetEgProfileId(profile);
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (id.empty() || !local_state) {
    return false;
  }
  ScopedDictPrefUpdate update(local_state, pref_names::kProfiles);
  SetLockedInMeta(update.Get(), id, locked);
  return true;
}

bool HasOpenWindow(Profile* profile) {
  if (!profile) {
    return false;
  }
  // Why the incognito profile too: an open incognito window of this profile
  // means the user already unlocked it in this session.
  return HasBrowsers(profile) ||
         HasBrowsers(profile->GetPrimaryOTRProfile(/*create_if_needed=*/false));
}

void GrantUnlockOnce(const base::FilePath& profile_path) {
  UnlockGrants().insert(profile_path);
}

bool ShouldAskToUnlock(Profile* profile) {
  if (!profile) {
    return false;
  }
  const bool just_unlocked = UnlockGrants().erase(profile->GetPath()) > 0;
  return MustAskToUnlock(IsLockedWithHello(profile), HasOpenWindow(profile),
                         just_unlocked);
}

}  // namespace eg::profile_lock
