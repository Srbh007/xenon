// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon restore cap (R5, B6-D13): Chromium's background tab loading policy
// loads at most eg.memory.awake_cap restored tabs (2 to 30, default 6) per
// browser session, across all profiles (its load counter is never reset);
// the rest stay unloaded (asleep) until clicked. Visible restored tabs load
// by themselves and do not wait for this policy. Helium's
// lazy-session-restore already keeps hidden restored tabs out of the policy,
// so this cap is a guard for tabs that reach the policy by other paths.

#ifndef CHROME_BROWSER_EG_MEMORY_STARTUP_EG_RESTORE_POLICY_H_
#define CHROME_BROWSER_EG_MEMORY_STARTUP_EG_RESTORE_POLICY_H_

#include <stddef.h>

class PrefService;

namespace eg::memory_startup {

// Clamps a raw eg.memory.awake_cap value to 2..30. Pure.
size_t ClampAwakeCap(int awake_cap);

// Returns eg.memory.awake_cap from `local_state`, clamped to 2..30. Returns
// the default (6) when `local_state` is nullptr or the pref is not
// registered (unit tests that run without Local State).
size_t MaxRestoredTabsToLoad(const PrefService* local_state);

}  // namespace eg::memory_startup

#endif  // CHROME_BROWSER_EG_MEMORY_STARTUP_EG_RESTORE_POLICY_H_
