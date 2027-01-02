// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/temp_profile/eg_temp_profile.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"

namespace eg::temp_profile {

namespace {

ProfileAttributesEntry* GetEntry(const Profile* profile) {
  if (!profile || !g_browser_process || !g_browser_process->profile_manager()) {
    return nullptr;
  }
  return g_browser_process->profile_manager()
      ->GetProfileAttributesStorage()
      .GetProfileAttributesWithPath(profile->GetPath());
}

// Shows the new profile in profile lists, then opens its first window.
void OnProfileInitialized(base::OnceCallback<void(Profile*)> done,
                          Profile* profile) {
  ProfileAttributesEntry* const entry = GetEntry(profile);
  // Why refuse a non-ephemeral profile: its data would outlive the window,
  // which is the one promise this profile makes.
  if (!entry || !entry->IsEphemeral()) {
    LOG(ERROR) << "EG temporary profile: could not create an ephemeral profile";
    std::move(done).Run(nullptr);
    return;
  }
  // Why un-omit: CreateMultiProfileAsync(is_hidden) makes the profile both
  // ephemeral and omitted; it stays ephemeral but must show in the picker
  // and switcher while it is open, so the user can go back to it.
  entry->SetIsOmitted(false);
  ::profiles::OpenBrowserWindowForProfile(
      base::OnceCallback<void(BrowserWindowInterface*)>(),
      /*always_create=*/true, /*is_new_profile=*/false,
      /*open_command_line_urls=*/false, profile);
  std::move(done).Run(profile);
}

}  // namespace

void CreateAndOpen(base::OnceCallback<void(Profile*)> done) {
  if (!g_browser_process || !g_browser_process->profile_manager()) {
    std::move(done).Run(nullptr);
    return;
  }
  // Why is_hidden: it registers the profile as ephemeral before its folder is
  // made, so a crash at any point still leaves it for the startup cleanup.
  ProfileManager::CreateMultiProfileAsync(
      kTemporaryProfileName,
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .ChooseAvatarIconIndexForNewProfile(),
      /*is_hidden=*/true,
      base::BindOnce(&OnProfileInitialized, std::move(done)));
}

bool IsTemporary(const Profile* profile) {
  const ProfileAttributesEntry* const entry = GetEntry(profile);
  return entry && entry->IsEphemeral();
}

}  // namespace eg::temp_profile
