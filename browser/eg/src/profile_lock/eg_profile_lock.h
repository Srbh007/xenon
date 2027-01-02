// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) profile lock (P5-05, F20), browser side: whether a profile is
// locked with Windows Hello (EgProfileMeta.lock_with_hello in Local State
// eg.profiles), the check every opener makes before a locked profile's first
// window (profiles::OpenBrowserWindowForProfile, startup's ProcessCmdLineImpl
// and CanOpenProfileOnStartup), and the unlock request. The Windows prompt
// lives in the UI layer (eg_profile_unlock.h) and is plugged in through
// SetUnlockPrompt(), so this low layer never links the password manager or
// device re-auth code.
//
// This is a UI lock, not encryption: the flag sits in Local State JSON and the
// profile's files stay readable on disk, as in any Chromium profile. It keeps
// people at this PC out of the profile's windows, nothing more.
//
// Known gap: a locked profile that is already loaded in background mode (an
// extension with a persistent background page) can still open windows
// through extensions or service workers without a prompt.

#ifndef CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_
#define CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_

#include "base/files/file_path.h"
#include "base/functional/callback.h"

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

// Whether opening a window for `profile` must ask for Windows Hello first:
// locked, no window open, and no prompt passed in the last
// kUnlockGrantLifetime. Does not use the grant up, so every check on the way
// to the first window agrees. UI thread only.
bool ShouldAskToUnlock(Profile* profile);

// For GetBrowserWindowCreationStatusForProfile(): true when no window may be
// created for `profile` (or the original profile of an incognito one) now,
// because it is locked, has no window and was not just unlocked. Callers that
// get the error status fail gently; openers that should ask use
// profiles::OpenBrowserWindowForProfile(), which shows the prompt.
bool BlocksWindowCreation(Profile* profile);

// The UI that asks the user: shows a prompt for `profile` and runs the
// callback with true when the user passed it. Set once by the UI layer at
// startup (eg::profile_lock::InstallUnlockPrompt()).
using UnlockPrompt = base::RepeatingCallback<void(Profile* profile,
                                                  base::OnceCallback<void(bool)>)>;
void SetUnlockPrompt(UnlockPrompt prompt);

// Asks to unlock `profile` through the installed prompt. Runs `done`
// asynchronously with `profile` after the user passed (the unlock is granted
// until the profile's first window is created, at most kUnlockGrantLifetime),
// or with nullptr when they cancelled or failed,
// when a prompt for this profile is already showing, or when no prompt is
// installed (fails closed). Keeps the profile loaded only while the prompt
// shows: after a cancel the profile may unload. UI thread only.
void RequestUnlock(Profile* profile, base::OnceCallback<void(Profile*)> done);

}  // namespace eg::profile_lock

#endif  // CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_H_
