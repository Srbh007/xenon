// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon disk cache cap; see eg_cache_cap.h.

#include "chrome/browser/eg/memory/eg_cache_cap.h"

#include <cstddef>

#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/memory/eg_memory_budget.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"

namespace eg::memory {

namespace {

// Local State dict with one entry per profile (prefs::kProfileAttributes in
// chrome/common/pref_names.h). Why the literal: it avoids a dependency on
// the profiles targets, which would create a cycle with //chrome/browser/net.
constexpr char kProfileAttributesPref[] = "profile.info_cache";

size_t CountProfiles(PrefService* local_state) {
  if (!local_state->FindPreference(kProfileAttributesPref)) {
    return 1;
  }
  return local_state->GetDict(kProfileAttributesPref).size();
}

}  // namespace

int GetCappedHttpCacheSize(int chromium_disk_cache_size) {
  PrefService* local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (!local_state) {
    return HttpCacheCapBytes(chromium_disk_cache_size,
                             pref_names::kMemoryProfileCacheMbDefault,
                             pref_names::kMemoryTotalCacheMbDefault, 1);
  }
  return HttpCacheCapBytes(
      chromium_disk_cache_size,
      local_state->GetInteger(pref_names::kMemoryProfileCacheMb),
      local_state->GetInteger(pref_names::kMemoryTotalCacheMb),
      CountProfiles(local_state));
}

}  // namespace eg::memory
