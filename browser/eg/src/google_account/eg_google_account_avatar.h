// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The current avatar of a profile as a PNG data URL, for the Xenon pages
// (NTP bar, eg-profiles): the Google photo when Xenon set one (B6-D10),
// otherwise whatever Chromium shows for the profile.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_AVATAR_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_AVATAR_H_

#include <string>

namespace base {
class FilePath;
}  // namespace base

namespace eg::google_account {

// "data:image/png;base64,..." of the avatar of the profile at
// `profile_path`, `size_px` square for a placeholder avatar; "" when the
// profile has no attributes entry or no image yet. UI thread.
std::string GetAvatarDataUrl(const base::FilePath& profile_path, int size_px);

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_AVATAR_H_
