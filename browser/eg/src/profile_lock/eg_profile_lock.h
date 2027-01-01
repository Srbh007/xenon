// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) profile lock (P5-05, F20), browser side: whether a profile is
// locked with Windows Hello (EgProfileMeta.lock_with_hello in Local State
// eg.profiles), and the check that profiles::OpenBrowserWindowForProfile()
// and CanOpenProfileOnStartup() make before a locked profile's first window
// opens. The prompt itself is in eg_profile_unlock.h.

#ifndef CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_
#define CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_

#include "base/files/file_path.h"

class Profile;

namespace eg::profile_lock {

// True when `profile` is a regular profile whose EgProfileMeta has
// lock_with_hello set. False for guest, off-the-record and system profiles
// and when Local State or the profile's attributes entry is missing.
bool IsLockedWithHello(const Profile* profile);

// Turns the lock on or off for `profile` (for the eg-profiles page and
// Settings). Returns false, and changes nothing, when the profile has no
// eg_profile_id or is not a regular profile.
bool SetLockedWithHello(const Profile* profile, bool locked);

// True when `profile`, or its incognito profile, has a browser window open.
bool HasOpenWindow(Profile* profile);

// Records that the user just passed the unlock prompt for the profile at
// `profile_path`. The next ShouldAskToUnlock() call for it uses this up.
void GrantUnlockOnce(const base::FilePath& profile_path);

// Whether opening a window for `profile` must ask for Windows Hello first:
// locked, no window open and not just unlocked. Always uses up the grant
// from GrantUnlockOnce(), so a grant never outlives the open it was for.
// UI thread only.
bool ShouldAskToUnlock(Profile* profile);

}  // namespace eg::profile_lock

#endif  // CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_
