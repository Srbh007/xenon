// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) startup set (P2-10): profiles whose EgProfileMeta has
// open_at_startup (Local State eg.profiles.<eg_profile_id>) open their
// windows when Xenon starts, next to Chromium's last-opened profiles.

#ifndef CHROME_BROWSER_EG_STARTUP_EG_STARTUP_PROFILES_H_
#define CHROME_BROWSER_EG_STARTUP_EG_STARTUP_PROFILES_H_

#include <string>
#include <vector>

class Profile;

namespace eg::startup {

// Key inside one EgProfileMeta dict (docs/architecture.md section 4.1).
inline constexpr char kOpenAtStartupKey[] = "open_at_startup";

// True when eg.profiles.<eg_profile_id>.open_at_startup is true.
bool IsOpenAtStartup(const std::string& eg_profile_id);

// Same for a loaded profile (looked up through its attributes entry).
bool IsOpenAtStartup(const Profile* profile);

// Returns the profiles StartupBrowserCreator should launch:
// `last_opened_profiles`, then (when `add_startup_profiles`) every
// open_at_startup profile not already listed, loaded now and skipped when
// locked, hidden or being deleted, so no profile opens twice. When the list
// isn't empty, `last_used_profile` (the rule-matched link, --profile-directory
// or last-used profile) is put first, added if it wasn't open last time, since
// it gets the command-line URLs and launches as the process-startup one.
std::vector<Profile*> GetProfilesToLaunch(
    const std::vector<Profile*>& last_opened_profiles,
    Profile* last_used_profile,
    bool add_startup_profiles);

}  // namespace eg::startup

#endif  // CHROME_BROWSER_EG_STARTUP_EG_STARTUP_PROFILES_H_
