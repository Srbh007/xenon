// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon GPU memory limits at startup; see eg_gpu_switches.h.

#include "chrome/browser/eg/memory_startup/eg_gpu_switches.h"

#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "gpu/command_buffer/service/gpu_switches.h"

namespace eg::memory_startup {

void AppendGpuMemorySwitches(base::CommandLine* command_line) {
  if (!command_line ||
      command_line->HasSwitch(switches::kForceGpuMemDiscardableLimitMb)) {
    return;
  }
  command_line->AppendSwitchASCII(
      switches::kForceGpuMemDiscardableLimitMb,
      base::NumberToString(kGpuDiscardableLimitMb));
}

}  // namespace eg::memory_startup
