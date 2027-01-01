// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) profile lock (P5-05, F20), Windows prompt: asks for Windows
// Hello or the Windows password before a locked profile's first window
// opens. Reuses Chromium's device-authentication code, the same code the
// password manager uses to re-auth: ChromeDeviceAuthenticatorFactory
// (Windows Hello on Windows 11, with the credential prompt as fallback), and
// password_manager_util_win::AuthenticateUser() when no browser window exists
// yet to own the prompt (the profile picker at startup).

#ifndef CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_
#define CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_

#include "base/functional/callback_forward.h"

class Profile;

namespace eg::profile_lock {

// Shows the unlock prompt for `profile`. Runs `done` asynchronously with
// `profile` after the user passed (the unlock is granted once, see
// GrantUnlockOnce()), or with nullptr when they cancelled or failed, when a
// prompt for this profile is already showing, or when no window can own the
// prompt (then the profile picker opens, so the user can pick the profile
// again). Keeps the profile loaded while the prompt shows. UI thread only.
void RequestUnlock(Profile* profile, base::OnceCallback<void(Profile*)> done);

}  // namespace eg::profile_lock

#endif  // CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_
