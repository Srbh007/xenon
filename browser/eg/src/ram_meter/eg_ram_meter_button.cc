// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// RAM meter toolbar button (P3-16). See eg_ram_meter_button.h.

#include "chrome/browser/eg/ram_meter/eg_ram_meter_button.h"

#include <utility>

#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace eg::ram_meter {

RamMeterButton::RamMeterButton(PressedCallback callback)
    : ToolbarButton(std::move(callback)) {
  // Why text only: the figure is the point of the button (DM5); an icon
  // would only take toolbar room from it.
  ShowReading(MemoryMeterSampler::Get().last_reading());
  UpdateObservation();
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

void RamMeterButton::OnMemoryReading(const MemoryReading& reading) {
  ShowReading(reading);
}

void RamMeterButton::UpdateObservation() {
  const bool want = GetVisible();
  if (want == observing_) {
    return;
  }
  observing_ = want;
  if (want) {
    MemoryMeterSampler::Get().AddObserver(this);
  } else {
    MemoryMeterSampler::Get().RemoveObserver(this);
  }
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
