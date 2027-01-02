// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_EG_PROFILES_EG_PROFILE_EMAIL_H_
#define CHROME_BROWSER_EG_PROFILES_EG_PROFILE_EMAIL_H_

#include <string>

namespace base {
class FilePath;
}  // namespace base

namespace eg::profiles {

// The Google email Xenon knows for the profile at `profile_path`: the
// EgProfileMeta `google_email` in Local State (set by the Chrome import and
// by the Google account service), read through the profile's eg_profile_id.
// Empty when the profile has no attributes entry, no eg_profile_id or no
// email. Chromium UI (the profile picker cards and the profile menu) shows
// it under the profile name; it never touches Chrome sign-in state.
// UI thread.
std::string GetProfileGoogleEmail(const base::FilePath& profile_path);

}  // namespace eg::profiles

#endif  // CHROME_BROWSER_EG_PROFILES_EG_PROFILE_EMAIL_H_
