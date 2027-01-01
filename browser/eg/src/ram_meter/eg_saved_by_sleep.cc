// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// "Saved by sleeping tabs" for the RAM meter. See eg_saved_by_sleep.h.

#include "chrome/browser/eg/ram_meter/eg_saved_by_sleep.h"

#include <cstdint>
#include <optional>

#include "base/functional/bind.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
#include "chrome/browser/eg/ram_meter/eg_memory_meter.h"

namespace eg::ram_meter {

namespace {

// Why nullopt when there is no policy: early startup, shutdown and tests
// have no Performance Manager graph; the tooltip then leaves "saved" out
// instead of showing a wrong 0.
std::optional<uint64_t> SavedKbFromMemoryPolicy() {
  const eg::memory::EgMemoryPolicy* policy =
      eg::memory::EgMemoryPolicy::Get();
  if (!policy) {
    return std::nullopt;
  }
  return policy->GetSnapshot().saved_bytes / 1024;
}

}  // namespace

void RegisterSavedBySleepProvider() {
  static bool registered = false;
  if (registered) {
    return;
  }
  registered = true;
  SetSavedBySleepProvider(base::BindRepeating(&SavedKbFromMemoryPolicy));
}

}  // namespace eg::ram_meter
