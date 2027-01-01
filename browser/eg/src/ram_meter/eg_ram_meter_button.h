// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon RAM meter toolbar button (P3-16, DM5, F48): shows the browser's
// total memory ("0.9 GB"), with "saved by sleeping tabs" in the tooltip, and
// opens chrome://eg-memory when pressed (the owner passes that callback).

#ifndef CHROME_BROWSER_EG_RAM_METER_EG_RAM_METER_BUTTON_H_
#define CHROME_BROWSER_EG_RAM_METER_EG_RAM_METER_BUTTON_H_

#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/ram_meter/eg_memory_meter.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "ui/base/metadata/metadata_header_macros.h"

namespace eg::ram_meter {

class RamMeterButton : public ToolbarButton,
                       public MemoryMeterSampler::Observer {
  METADATA_HEADER(RamMeterButton, ToolbarButton)

 public:
  explicit RamMeterButton(PressedCallback callback);
  RamMeterButton(const RamMeterButton&) = delete;
  RamMeterButton& operator=(const RamMeterButton&) = delete;
  ~RamMeterButton() override;

  // views::View:
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;
  void AddedToWidget() override;
  void RemovedFromWidget() override;

  // MemoryMeterSampler::Observer:
  void OnMemoryReading(const MemoryReading& reading) override;

 private:
  // Watches the sampler only while this button is visible in a window, so a
  // hidden meter (eg.toolbar.buttons without ram_meter) never samples.
  // Stopping is immediate; starting waits one task (StartObservingIfWanted)
  // so the toolbar can apply eg.toolbar.buttons first.
  void UpdateObservation();
  void StartObservingIfWanted();
  bool WantsObservation() const;
  void ShowReading(const std::optional<MemoryReading>& reading);

  bool observing_ = false;
  bool start_pending_ = false;
  base::WeakPtrFactory<RamMeterButton> weak_factory_{this};
};

}  // namespace eg::ram_meter

#endif  // CHROME_BROWSER_EG_RAM_METER_EG_RAM_METER_BUTTON_H_
