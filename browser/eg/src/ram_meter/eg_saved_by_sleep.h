// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Connects the RAM meter's "saved by sleeping tabs" figure (P3-16, DM5) to
// the memory budget policy (P3-11, eg::memory::EgMemoryPolicy). Kept in the
// meter's own files so the policy does not need to know about the meter.

#ifndef CHROME_BROWSER_EG_RAM_METER_EG_SAVED_BY_SLEEP_H_
#define CHROME_BROWSER_EG_RAM_METER_EG_SAVED_BY_SLEEP_H_

namespace eg::ram_meter {

// Sets the sampler's SavedBySleepProvider to read
// EgMemoryPolicy::Get()->GetSnapshot().saved_bytes. Safe to call more than
// once; only the first call registers. UI thread only.
void RegisterSavedBySleepProvider();

}  // namespace eg::ram_meter

#endif  // CHROME_BROWSER_EG_RAM_METER_EG_SAVED_BY_SLEEP_H_
