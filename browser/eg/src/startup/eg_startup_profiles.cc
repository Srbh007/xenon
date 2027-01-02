// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/startup/eg_startup_profiles.h"

#include <algorithm>
#include <vector>

#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/importer/eg_chrome_email_backfill.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/prefs/pref_service.h"

namespace eg::startup {

bool IsOpenAtStartup(const std::string& eg_profile_id) {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || eg_profile_id.empty()) {
    return false;
  }
  // Why FindDict and not a dotted path: the keys are uuids, kept whole.
  const base::DictValue* meta =
      local_state->GetDict(eg::pref_names::kProfiles).FindDict(eg_profile_id);
  return meta && meta->FindBool(kOpenAtStartupKey).value_or(false);
}

bool IsOpenAtStartup(const Profile* profile) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile || !profile_manager) {
    return false;
  }
  ProfileAttributesEntry* entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  return entry && IsOpenAtStartup(entry->GetEgProfileId());
}

std::vector<Profile*> GetProfilesToLaunch(
    const std::vector<Profile*>& last_opened_profiles,
    Profile* last_used_profile,
    bool add_startup_profiles) {
  // Build 6 (D11): profiles imported from Chrome before build 6 get their
  // Google e-mail and photo once. Here because this runs on the UI thread at
  // every browser start that opens windows; it only posts a task.
  eg::importer::MaybeBackfillImportedEmails(g_browser_process->local_state());
  std::vector<Profile*> profiles = last_opened_profiles;
  // Why not with an incognito or guest last-used profile and nothing else
  // open: Chromium restores that one through its own path, which a non-empty
  // list would skip.
  bool last_used_is_regular = last_used_profile &&
                              !last_used_profile->IsOffTheRecord() &&
                              !last_used_profile->IsGuestSession();
  if (profiles.empty() && !last_used_is_regular) {
    return profiles;
  }
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (add_startup_profiles && profile_manager) {
    for (ProfileAttributesEntry* entry :
         profile_manager->GetProfileAttributesStorage()
             .GetAllProfilesAttributes()) {
      // Why the deletion check: GetProfile() would bring back a profile the
      // user just deleted.
      if (entry->IsSigninRequired() || entry->IsOmitted() ||
          !IsOpenAtStartup(entry->GetEgProfileId()) ||
          IsProfileDirectoryMarkedForDeletion(entry->GetPath())) {
        continue;
      }
      // Synchronous load, as ProfileManager::GetLastOpenedProfiles() does at
      // startup. An already loaded profile comes back as the same pointer.
      Profile* profile = profile_manager->GetProfile(entry->GetPath());
      if (profile && std::ranges::find(profiles, profile) == profiles.end()) {
        profiles.push_back(profile);
      }
    }
  }
  // Why first: ProcessLastOpenedProfiles() launches only the first profile
  // as the process-startup one, and that must be the profile that gets the
  // command-line URLs (a rule-matched link or the last-used profile).
  if (!profiles.empty() && last_used_is_regular) {
    std::erase(profiles, last_used_profile);
    profiles.insert(profiles.begin(), last_used_profile);
  }
  return profiles;
}

}  // namespace eg::startup
