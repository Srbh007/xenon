// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profiles/eg_profile_email.h"

#include "base/files/file_path.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/prefs/pref_service.h"

namespace eg::profiles {

std::string GetProfileGoogleEmail(const base::FilePath& profile_path) {
  if (profile_path.empty() || !g_browser_process) {
    return std::string();
  }
  ProfileManager* const profile_manager = g_browser_process->profile_manager();
  const PrefService* const local_state = g_browser_process->local_state();
  if (!profile_manager || !local_state) {
    return std::string();
  }
  const ProfileAttributesEntry* const entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile_path);
  if (!entry) {
    return std::string();
  }
  const std::string eg_profile_id = entry->GetEgProfileId();
  if (eg_profile_id.empty()) {
    return std::string();
  }
  return google_account::ReadGoogleAccountMeta(*local_state, eg_profile_id)
      .email;
}

}  // namespace eg::profiles
