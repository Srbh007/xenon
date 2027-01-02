// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser-wide RAM meter sampler and its text (P3-16, DM5). See
// eg_memory_meter.h.

#include "chrome/browser/eg/ram_meter/eg_memory_meter.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/number_formatting.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/process/process_handle.h"
#include "services/resource_coordinator/public/cpp/memory_instrumentation/memory_instrumentation.h"

namespace eg::ram_meter {

namespace {

// Why a function-local static: the provider is set by the memory budget at
// startup and read by the sampler; both live on the UI thread.
SavedBySleepProvider& SavedProvider() {
  static base::NoDestructor<SavedBySleepProvider> provider;
  return *provider;
}

constexpr double kKbPerGb = 1024.0 * 1024.0;

// Why 3 ticks (30 s): a reply that never comes must not freeze the meter;
// after this many skipped ticks the request counts as lost.
constexpr int kMaxSkippedTicks = 3;

}  // namespace

void SetSavedBySleepProvider(SavedBySleepProvider provider) {
  SavedProvider() = std::move(provider);
}

std::u16string FormatGigabytes(uint64_t kb) {
  // Why GB with one decimal even under 1 GB: the promise is "under 1 GB"
  // (DM5 shows "0.9 GB"), so one unit keeps readings comparable.
  return base::FormatDouble(static_cast<double>(kb) / kKbPerGb, 1) + u" GB";
}

// Why plain English strings, not grit ids: adding ids means editing the
// shared generated_resources.grd that other build lanes also patch. The
// strings move to a Xenon .grdp when the pages get their translations.
std::u16string FormatMeterTooltip(const MemoryReading& reading) {
  std::u16string text = u"Xenon is using " +
                        FormatGigabytes(reading.total_private_kb);
  if (reading.saved_kb.has_value()) {
    text += u" \u00B7 " + FormatGigabytes(*reading.saved_kb) +
            u" saved by sleeping tabs";
  }
  text += u"\nClick to see memory per profile and tab";
  return text;
}

std::u16string FormatMeterAccessibleName(
    const std::optional<MemoryReading>& reading) {
  if (!reading.has_value()) {
    return u"Memory use";
  }
  return u"Memory use " + FormatGigabytes(reading->total_private_kb);
}

// static
MemoryMeterSampler& MemoryMeterSampler::Get() {
  static base::NoDestructor<MemoryMeterSampler> sampler;
  return *sampler;
}

MemoryMeterSampler::MemoryMeterSampler() = default;
MemoryMeterSampler::~MemoryMeterSampler() = default;

void MemoryMeterSampler::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
  if (last_reading_.has_value()) {
    // Why: a new window shows the current figure at once, not after 10 s.
    observer->OnMemoryReading(*last_reading_);
  }
  if (!timer_.IsRunning()) {
    timer_.Start(FROM_HERE, kSampleInterval,
                 base::BindRepeating(&MemoryMeterSampler::Sample,
                                     base::Unretained(this)));
    Sample();
  }
}

void MemoryMeterSampler::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
  if (observers_.empty()) {
    // Why: no visible meter means no reason to wake up every 10 s (R7).
    timer_.Stop();
  }
}

void MemoryMeterSampler::Sample() {
  // Why skip while one is in flight: a slow dump must not pile up requests.
  if (request_in_flight_) {
    if (++skipped_ticks_ < kMaxSkippedTicks) {
      return;
    }
    // Why invalidate: a late reply to the lost request must not land after
    // the new one and show an older figure.
    LOG(WARNING) << "EG RAM meter: no memory dump reply after "
                 << skipped_ticks_ << " ticks; asking again";
    weak_factory_.InvalidateWeakPtrs();
    request_in_flight_ = false;
  }
  skipped_ticks_ = 0;
  auto* instrumentation =
      memory_instrumentation::MemoryInstrumentation::GetInstance();
  if (!instrumentation) {
    // Why: unit tests and very early startup have no instrumentation yet;
    // the next tick tries again.
    return;
  }
  request_in_flight_ = true;
  // Why RequestPrivateMemoryFootprint: it reads only the OS counters of each
  // process (no allocator dumps), so it is cheap enough for every 10 s, and
  // the null pid asks for every process of this browser.
  instrumentation->RequestPrivateMemoryFootprint(
      base::kNullProcessId, base::BindOnce(&MemoryMeterSampler::OnDump,
                                           weak_factory_.GetWeakPtr()));
}

void MemoryMeterSampler::OnDump(
    memory_instrumentation::mojom::RequestOutcome outcome,
    std::unique_ptr<memory_instrumentation::GlobalMemoryDump> dump) {
  request_in_flight_ = false;
  if (outcome != memory_instrumentation::mojom::RequestOutcome::kSuccess ||
      !dump) {
    // Why once: a broken dump would otherwise log every 10 s; the meter
    // keeps its last figure and tries again on the next tick.
    if (!logged_failure_) {
      LOG(WARNING) << "EG RAM meter: memory dump failed, outcome "
                   << static_cast<int>(outcome);
      logged_failure_ = true;
    }
    return;
  }
  logged_failure_ = false;

  MemoryReading reading;
  for (const auto& process : dump->process_dumps()) {
    reading.total_private_kb += process.os_dump().private_footprint_kb;
  }
  if (SavedProvider()) {
    reading.saved_kb = SavedProvider().Run();
  }
  last_reading_ = reading;
  for (Observer& observer : observers_) {
    observer.OnMemoryReading(reading);
  }
}

}  // namespace eg::ram_meter
