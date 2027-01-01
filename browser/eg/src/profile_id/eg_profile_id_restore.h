// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// A profile created by a .egbak restore (P4-15) takes back the
// eg_profile_id it had on the old PC, so sync and the next restore match it.
// Everything EG keeps keyed by the id it got at creation moves with it:
// its eg.profiles meta entry and the link rules that name it.

#ifndef CHROME_BROWSER_EG_PROFILE_ID_EG_PROFILE_ID_RESTORE_H_
#define CHROME_BROWSER_EG_PROFILE_ID_EG_PROFILE_ID_RESTORE_H_

#include <string>

class PrefService;
class ProfileAttributesEntry;

namespace eg {

// Sets `entry`'s id to `eg_profile_id` (a lowercase uuid; anything else is
// ignored) and re-keys Local State data from the old id. Where both ids
// already have a meta entry, the restored one wins key by key and the old
// one only fills keys it lacks. UI thread.
void SetEgProfileIdForRestore(ProfileAttributesEntry& entry,
                              PrefService& local_state,
                              const std::string& eg_profile_id);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_PROFILE_ID_EG_PROFILE_ID_RESTORE_H_
