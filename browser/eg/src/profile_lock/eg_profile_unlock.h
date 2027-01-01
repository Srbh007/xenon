// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) profile lock (P5-05, F20), Windows prompt (UI layer). Reuses
// Chromium's device-authentication code, the code the password manager uses
// to re-auth: ChromeDeviceAuthenticatorFactory (Windows Hello on Windows 11,
// the credential prompt as fallback) when a browser window can own the
// prompt, and password_manager_util_win::AuthenticateUser() owned by the
// profile picker when the picker is open. Compiled into //chrome/browser:core
// and plugged into the low layer with eg::profile_lock::SetUnlockPrompt().

#ifndef CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_
#define CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_

#include "build/build_config.h"

namespace eg::profile_lock {

// Installs the Windows prompt. Called once from
// BrowserProcessImpl::PreMainMessageLoopRun(), before any profile opens.
void InstallUnlockPrompt();

// True when this PC has a Windows sign-in (password, PIN or Windows Hello)
// that a prompt can check. Without one Chromium's prompt lets everyone in, so
// the eg-profiles page warns before it turns the lock on.
#if BUILDFLAG(IS_WIN)
bool CanLock();
#else
// Why false: only the Windows prompt exists, so elsewhere a lock could never
// be passed.
inline bool CanLock() {
  return false;
}
#endif  // BUILDFLAG(IS_WIN)

}  // namespace eg::profile_lock

#endif  // CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_UNLOCK_H_
