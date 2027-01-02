// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon GPU memory limits at startup (R5, B6-D13). The GPU process keeps
// decoded images for out-of-process raster in its discardable transfer cache
// (gpu::ServiceTransferCache), 192 MB by default (256 MB on PCs with 4 GB of
// RAM or more). Xenon caps it at 64 MB.

#ifndef CHROME_BROWSER_EG_MEMORY_STARTUP_EG_GPU_SWITCHES_H_
#define CHROME_BROWSER_EG_MEMORY_STARTUP_EG_GPU_SWITCHES_H_

namespace base {
class CommandLine;
}  // namespace base

namespace eg::memory_startup {

// The GPU discardable cache limit Xenon sets, in MB.
inline constexpr int kGpuDiscardableLimitMb = 64;

// Appends --force-gpu-mem-discardable-limit-mb=64 to `command_line` unless
// the switch is already there (a value the user passed wins). Called on the
// browser command line in ChromeBrowserMainParts::PreCreateThreads(), before
// BrowserMainLoop starts the GPU process; the browser serialises the value
// into the GPU process's --gpu-preferences. Does nothing for nullptr.
void AppendGpuMemorySwitches(base::CommandLine* command_line);

}  // namespace eg::memory_startup

#endif  // CHROME_BROWSER_EG_MEMORY_STARTUP_EG_GPU_SWITCHES_H_
