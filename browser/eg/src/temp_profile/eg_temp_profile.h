// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) temporary profile (P5-06, F23): a profile whose data is deleted
// when its last window closes. Built on Chromium's ephemeral profiles
// (ProfileAttributesEntry::IsEphemeral()): ProfileManager deletes an
// ephemeral profile's folder when its last keep-alive goes (its last window
// closed), and DeleteProfileHelper::CleanUpEphemeralProfiles() deletes any
// left over at the next start, for example after a crash. Callers: the
// eg-profiles page, the profile switcher and the profile picker.

#ifndef CHROME_BROWSER_EG_TEMP_PROFILE_EG_TEMP_PROFILE_H_
#define CHROME_BROWSER_EG_TEMP_PROFILE_EG_TEMP_PROFILE_H_

#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"

class Profile;

namespace eg::temp_profile {

// The name a temporary profile gets (the user may rename it).
inline constexpr char16_t kTemporaryProfileName[] = u"Temporary";

// Creates a temporary profile and opens a window for it. Runs `done` with the
// new profile, or with nullptr when it could not be created. UI thread only.
void CreateAndOpen(base::OnceCallback<void(Profile*)> done = base::DoNothing());

// True when `profile` is a temporary (ephemeral) profile, so the UI can mark
// it and warn that its data goes when its last window closes.
bool IsTemporary(const Profile* profile);

}  // namespace eg::temp_profile

#endif  // CHROME_BROWSER_EG_TEMP_PROFILE_EG_TEMP_PROFILE_H_
