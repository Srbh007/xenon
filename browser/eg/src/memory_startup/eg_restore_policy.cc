// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon restore cap; see eg_restore_policy.h.

#include "chrome/browser/eg/memory_startup/eg_restore_policy.h"

#include <algorithm>

#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"

namespace eg::memory_startup {

size_t ClampAwakeCap(int awake_cap) {
  // The clamp keeps the value positive, so the cast cannot wrap.
  return static_cast<size_t>(std::clamp(awake_cap,
                                        pref_names::kMemoryAwakeCapMin,
                                        pref_names::kMemoryAwakeCapMax));
}

size_t MaxRestoredTabsToLoad(const PrefService* local_state) {
  if (!local_state) {
    return ClampAwakeCap(pref_names::kMemoryAwakeCapDefault);
  }
  const PrefService::Preference* pref =
      local_state->FindPreference(pref_names::kMemoryAwakeCap);
  if (!pref || !pref->GetValue() || !pref->GetValue()->is_int()) {
    return ClampAwakeCap(pref_names::kMemoryAwakeCapDefault);
  }
  return ClampAwakeCap(pref->GetValue()->GetInt());
}

}  // namespace eg::memory_startup
