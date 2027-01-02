// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_google_avatar_setter.h"

#include <cstdint>
#include <map>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/memory/ref_counted_memory.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_thread.h"
#include "crypto/sha2.h"
#include "ui/gfx/image/image.h"

namespace eg::google_account {

namespace {

std::map<base::FilePath, PendingAvatarWrite>& PendingWrites() {
  static base::NoDestructor<std::map<base::FilePath, PendingAvatarWrite>>
      writes;
  return *writes;
}

ProfileAttributesEntry* FindEntry(const base::FilePath& profile_path) {
  if (!g_browser_process || !g_browser_process->profile_manager()) {
    return nullptr;
  }
  return g_browser_process->profile_manager()
      ->GetProfileAttributesStorage()
      .GetProfileAttributesWithPath(profile_path);
}

}  // namespace

PendingAvatarWrite::PendingAvatarWrite() = default;
PendingAvatarWrite::PendingAvatarWrite(const PendingAvatarWrite&) = default;
PendingAvatarWrite& PendingAvatarWrite::operator=(const PendingAvatarWrite&) =
    default;
PendingAvatarWrite::~PendingAvatarWrite() = default;

std::string HashAvatarPng(const gfx::Image& image) {
  if (image.IsEmpty()) {
    return std::string();
  }
  const scoped_refptr<base::RefCountedMemory> png = image.As1xPNGBytes();
  if (!png || png->size() == 0) {
    return std::string();
  }
  return base::HexEncodeLower(
      crypto::SHA256Hash(base::span<const uint8_t>(*png)));
}

void SetGoogleAvatar(Profile* profile, const gfx::Image& image) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!profile || profile->IsOffTheRecord() || profile->IsGuestSession() ||
      profile->IsSystemProfile() || image.IsEmpty() || !g_browser_process ||
      !g_browser_process->local_state()) {
    return;
  }
  const base::FilePath profile_path = profile->GetPath();
  ProfileAttributesEntry* entry = FindEntry(profile_path);
  if (!entry) {
    return;
  }
  const std::string eg_profile_id = entry->GetEgProfileId();
  PrefService& local_state = *g_browser_process->local_state();
  // Why: B6-D10, an avatar the user picked is never replaced.
  if (GetMetaString(local_state, eg_profile_id, kAvatarSourceKey) ==
      kAvatarSourceUser) {
    return;
  }
  const std::string hash = HashAvatarPng(image);
  if (hash.empty()) {
    return;
  }

  // The token goes in before the first write, because each write below
  // notifies OnProfileAvatarChanged.
  PendingAvatarWrite& token = PendingWrites()[profile_path];
  token.file_name =
      base::FilePath(profiles::kCustomAvatarPictureFileName).MaybeAsASCII();
  token.png_sha256 = hash;
  token.started = base::TimeTicks::Now();
  const std::string old_source =
      GetMetaString(local_state, eg_profile_id, kAvatarSourceKey);
  const std::string old_hash =
      GetMetaString(local_state, eg_profile_id, kGoogleAvatarSha256Key);
  SetMetaString(local_state, eg_profile_id, kGoogleAvatarSha256Key, hash);
  SetMetaString(local_state, eg_profile_id, kAvatarSourceKey,
                kAvatarSourceGoogle);

  // Why this order: ProfileImpl::UpdateAvatarInStorage copies these prefs to
  // the entry, and Helium's ShouldUpdateCustomAvatarPicture only lets a new
  // picture replace an old one while the custom (or default) flag is set.
  PrefService* const prefs = profile->GetPrefs();
  prefs->SetBoolean(prefs::kProfileUsingCustomAvatar, true);
  prefs->SetBoolean(prefs::kProfileUsingDefaultAvatar, false);

  // Why look the entry up again: the pref observers above ran arbitrary code.
  entry = FindEntry(profile_path);
  if (!entry) {
    ClearPendingAvatarWrite(profile_path);
    return;
  }
  entry->SetCustomAvatarPicture(image);

  // Every notification of the write ran synchronously above; a token still
  // held means the picture did not go in (Helium refused it). Drop it so a
  // later user change is seen, and undo the meta when our photo is not the
  // one the profile shows.
  if (FindPendingAvatarWrite(profile_path)) {
    ClearPendingAvatarWrite(profile_path);
    entry = FindEntry(profile_path);
    const gfx::Image* const shown =
        entry ? entry->GetCustomAvatarPicture() : nullptr;
    if (!shown || HashAvatarPng(*shown) != hash) {
      SetMetaString(local_state, eg_profile_id, kGoogleAvatarSha256Key,
                    old_hash);
      SetMetaString(local_state, eg_profile_id, kAvatarSourceKey, old_source);
    }
  }
}

const PendingAvatarWrite* FindPendingAvatarWrite(
    const base::FilePath& profile_path) {
  auto it = PendingWrites().find(profile_path);
  if (it == PendingWrites().end()) {
    return nullptr;
  }
  if (base::TimeTicks::Now() - it->second.started >
      kPendingAvatarWriteLifetime) {
    PendingWrites().erase(it);
    return nullptr;
  }
  return &it->second;
}

void ClearPendingAvatarWrite(const base::FilePath& profile_path) {
  PendingWrites().erase(profile_path);
}

}  // namespace eg::google_account
