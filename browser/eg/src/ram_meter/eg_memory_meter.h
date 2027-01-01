// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon RAM meter data (P3-16, DM5): the private memory of every browser
// process, summed, the same metric the memory budget (P3-11) and the RAM
// harness use (architecture section 7, "RAM budget"). One browser-wide
// sampler polls every 10 s while at least one meter watches, and stops when
// none does.

#ifndef CHROME_BROWSER_EG_RAM_METER_EG_MEMORY_METER_H_
#define CHROME_BROWSER_EG_RAM_METER_EG_MEMORY_METER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "services/resource_coordinator/public/cpp/memory_instrumentation/global_memory_dump.h"

namespace eg::ram_meter {

// The page the meter opens (architecture section 5).
inline constexpr char kEgMemoryPageUrl[] = "chrome://eg-memory";

// How often the meter refreshes. Same period as the memory budget check.
inline constexpr base::TimeDelta kSampleInterval = base::Seconds(10);

struct MemoryReading {
  // Private memory of every browser process, in KiB.
  uint64_t total_private_kb = 0;
  // Memory freed by sleeping tabs, in KiB, once the memory budget (P3-11)
  // reports it; nullopt until then.
  std::optional<uint64_t> saved_kb;
};

// Seam for the memory budget (P3-11): returns the KiB its sleeping tabs
// freed, or nullopt if it has no figure. Called on the UI thread at each
// sample. Passing a null callback removes the provider.
using SavedBySleepProvider = base::RepeatingCallback<std::optional<uint64_t>()>;
void SetSavedBySleepProvider(SavedBySleepProvider provider);

// "0.9 GB": KiB shown in GB with one decimal, in the UI locale.
std::u16string FormatGigabytes(uint64_t kb);

// Tooltip: "Xenon is using 0.9 GB" plus " · 3.2 GB saved by sleeping tabs"
// when `reading.saved_kb` is set, then the click hint.
std::u16string FormatMeterTooltip(const MemoryReading& reading);

// Accessible name: "Memory use 0.9 GB" (or "Memory use" before a reading).
std::u16string FormatMeterAccessibleName(
    const std::optional<MemoryReading>& reading);

class MemoryMeterSampler {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnMemoryReading(const MemoryReading& reading) = 0;
  };

  // The one browser-wide sampler. UI thread only.
  static MemoryMeterSampler& Get();

  MemoryMeterSampler(const MemoryMeterSampler&) = delete;
  MemoryMeterSampler& operator=(const MemoryMeterSampler&) = delete;

  // Adding the first observer starts polling (and samples at once); removing
  // the last one stops it.
  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // The newest reading, or nullopt before the first sample lands.
  const std::optional<MemoryReading>& last_reading() const {
    return last_reading_;
  }

 private:
  friend class base::NoDestructor<MemoryMeterSampler>;

  MemoryMeterSampler();
  ~MemoryMeterSampler();

  void Sample();
  void OnDump(
      memory_instrumentation::mojom::RequestOutcome outcome,
      std::unique_ptr<memory_instrumentation::GlobalMemoryDump> dump);

  base::ObserverList<Observer> observers_;
  base::RepeatingTimer timer_;
  std::optional<MemoryReading> last_reading_;
  bool request_in_flight_ = false;
  // Ticks skipped while a request was in flight; see kMaxSkippedTicks.
  int skipped_ticks_ = 0;
  bool logged_failure_ = false;
  base::WeakPtrFactory<MemoryMeterSampler> weak_factory_{this};
};

}  // namespace eg::ram_meter

#endif  // CHROME_BROWSER_EG_RAM_METER_EG_MEMORY_METER_H_
