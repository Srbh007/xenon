// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) profile lock (P5-05, F20), pure logic: reads and writes
// EgProfileMeta.lock_with_hello in the Local State eg.profiles dict and
// decides whether opening a profile must ask for Windows Hello first. No
// browser deps, so its unit test runs without a browser.

#ifndef CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_META_H_
#define CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_META_H_

#include <string_view>

#include "base/time/time.h"
#include "base/values.h"

namespace eg::profile_lock {

// EgProfileMeta key (architecture section 4.1).
inline constexpr char kLockWithHelloKey[] = "lock_with_hello";

// True when the EgProfileMeta of `eg_profile_id` in `profiles` (the value of
// eg.profiles) has lock_with_hello set to true. A missing id, dict or key
// means unlocked.
bool IsLockedInMeta(const base::DictValue& profiles,
                    std::string_view eg_profile_id);

// Sets lock_with_hello for `eg_profile_id`, creating its EgProfileMeta dict
// when missing; other keys of the dict are kept. Does nothing for an empty id.
void SetLockedInMeta(base::DictValue& profiles,
                     std::string_view eg_profile_id,
                     bool locked);

// How long a passed prompt lets the profile open without asking again. Why a
// short time and not "once": after the prompt, one open can pass several
// checks (startup's CanOpenProfileOnStartup, then the window opener); the
// grant ends as soon as a window is open, or after this time.
inline constexpr base::TimeDelta kUnlockGrantLifetime = base::Seconds(30);

// Whether opening a profile must ask first. `has_open_window`: the profile
// already has a window, so it was unlocked and Ctrl+N or switching back does
// not ask again. `recently_unlocked`: the user passed the prompt a moment ago
// and this is the open it was for.
bool MustAskToUnlock(bool locked, bool has_open_window, bool recently_unlocked);

// True while a grant made at `granted_at` still holds at `now`.
bool IsUnlockGrantFresh(base::TimeTicks granted_at, base::TimeTicks now);

}  // namespace eg::profile_lock

#endif  // CHROME_BROWSER_EG_PROFILE_LOCK_EG_PROFILE_LOCK_META_H_
