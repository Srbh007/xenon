// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Sets a profile's avatar to its Google photo through Helium's custom avatar
// API (B6-D10), for the Google account service (ListAccounts photo) and the
// Chrome import (Chrome's local "Google Profile Picture.png", B6-D11). Marks
// the write with a pending-write token so the service can tell its own
// avatar changes from the user's.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_AVATAR_SETTER_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_AVATAR_SETTER_H_

#include <string>

#include "base/time/time.h"

class Profile;

namespace base {
class FilePath;
}  // namespace base

namespace gfx {
class Image;
}  // namespace gfx

namespace eg::google_account {

// The avatar write Xenon is making for one profile.
struct PendingAvatarWrite {
  PendingAvatarWrite();
  PendingAvatarWrite(const PendingAvatarWrite&);
  PendingAvatarWrite& operator=(const PendingAvatarWrite&);
  ~PendingAvatarWrite();

  // Helium's custom avatar file name in the profile folder.
  std::string file_name;
  // HashAvatarPng() of the image being written.
  std::string png_sha256;
  base::TimeTicks started;
};

// A token older than this is dropped unmatched (the write did not notify).
inline constexpr base::TimeDelta kPendingAvatarWriteLifetime =
    base::Seconds(30);

// Sets `image` as the custom avatar of `profile`: profile prefs
// profile.using_custom_avatar = true and profile.using_default_avatar =
// false first (Helium's ShouldUpdateCustomAvatarPicture needs the custom
// flag), then ProfileAttributesEntry::SetCustomAvatarPicture(). Writes
// avatar_source = "google" and google_avatar_sha256 to EgProfileMeta. Does
// nothing when avatar_source is "user", for an empty image, or for
// off-the-record, guest and entry-less profiles. UI thread.
void SetGoogleAvatar(Profile* profile, const gfx::Image& image);

// Lower-case hex SHA-256 of `image`'s 1x PNG bytes, or "" for an empty
// image. For an image read from the avatar file these are the file's bytes.
std::string HashAvatarPng(const gfx::Image& image);

// The pending write of the profile at `profile_path`, or nullptr. UI thread.
const PendingAvatarWrite* FindPendingAvatarWrite(
    const base::FilePath& profile_path);

// Drops the pending write of the profile at `profile_path`. UI thread.
void ClearPendingAvatarWrite(const base::FilePath& profile_path);

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_AVATAR_SETTER_H_
