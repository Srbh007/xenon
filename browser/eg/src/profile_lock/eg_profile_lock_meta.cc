// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_lock_meta.h"

namespace eg::profile_lock {

bool IsLockedInMeta(const base::DictValue& profiles,
                    std::string_view eg_profile_id) {
  if (eg_profile_id.empty()) {
    return false;
  }
  const base::DictValue* meta = profiles.FindDict(eg_profile_id);
  // Why value_or(false): only an explicit true locks; a missing or non-bool
  // value (hand-edited Local State) must not lock the user out.
  return meta && meta->FindBool(kLockWithHelloKey).value_or(false);
}

void SetLockedInMeta(base::DictValue& profiles,
                     std::string_view eg_profile_id,
                     bool locked) {
  if (eg_profile_id.empty()) {
    return;
  }
  // Why EnsureDict: a profile may have no EgProfileMeta yet (no colour or
  // group chosen); the other keys of an existing dict stay as they are.
  profiles.EnsureDict(eg_profile_id)->Set(kLockWithHelloKey, locked);
}

bool MustAskToUnlock(bool locked,
                     bool has_open_window,
                     bool recently_unlocked) {
  return locked && !has_open_window && !recently_unlocked;
}

bool IsUnlockGrantFresh(base::TimeTicks granted_at, base::TimeTicks now) {
  // Why the lower bound too: a grant from the future (a clock bug) is stale.
  return !granted_at.is_null() && now >= granted_at &&
         now - granted_at <= kUnlockGrantLifetime;
}

}  // namespace eg::profile_lock
