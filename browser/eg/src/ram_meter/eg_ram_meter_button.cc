// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// RAM meter toolbar button (P3-16). See eg_ram_meter_button.h.

#include "chrome/browser/eg/ram_meter/eg_ram_meter_button.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/eg/ram_meter/eg_saved_by_sleep.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace eg::ram_meter {

RamMeterButton::RamMeterButton(PressedCallback callback)
    : ToolbarButton(std::move(callback)) {
  // Why text only: the figure is the point of the button (DM5); an icon
  // would only take toolbar room from it.
  ShowReading(MemoryMeterSampler::Get().last_reading());
  RegisterSavedBySleepProvider();
}

RamMeterButton::~RamMeterButton() {
  if (observing_) {
    MemoryMeterSampler::Get().RemoveObserver(this);
  }
}

void RamMeterButton::VisibilityChanged(views::View* starting_from,
                                       bool is_visible) {
  ToolbarButton::VisibilityChanged(starting_from, is_visible);
  UpdateObservation();
}

void RamMeterButton::AddedToWidget() {
  ToolbarButton::AddedToWidget();
  UpdateObservation();
}

void RamMeterButton::RemovedFromWidget() {
  ToolbarButton::RemovedFromWidget();
  UpdateObservation();
}

void RamMeterButton::OnMemoryReading(const MemoryReading& reading) {
  ShowReading(reading);
}

bool RamMeterButton::WantsObservation() const {
  return GetVisible() && GetWidget();
}

void RamMeterButton::UpdateObservation() {
  if (!WantsObservation()) {
    if (observing_) {
      observing_ = false;
      MemoryMeterSampler::Get().RemoveObserver(this);
    }
    return;
  }
  if (observing_ || start_pending_) {
    return;
  }
  // Why post: the toolbar adds this button visible and hides it later in
  // the same Init() when eg.toolbar.buttons leaves ram_meter out; starting
  // now would take one sample for a meter nobody sees.
  start_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RamMeterButton::StartObservingIfWanted,
                                weak_factory_.GetWeakPtr()));
}

void RamMeterButton::StartObservingIfWanted() {
  start_pending_ = false;
  if (observing_ || !WantsObservation()) {
    return;
  }
  observing_ = true;
  MemoryMeterSampler::Get().AddObserver(this);
}

void RamMeterButton::ShowReading(const std::optional<MemoryReading>& reading) {
  // Why "-- GB" before the first reading: the button keeps its width from
  // the start, so the toolbar does not jump when the figure lands.
  SetText(reading.has_value() ? FormatGigabytes(reading->total_private_kb)
                              : std::u16string(u"-- GB"));
  GetViewAccessibility().SetName(FormatMeterAccessibleName(reading));
  SetTooltipText(reading.has_value()
                     ? FormatMeterTooltip(*reading)
                     : std::u16string(u"Xenon memory use"));
}

BEGIN_METADATA(RamMeterButton)
END_METADATA

}  // namespace eg::ram_meter
