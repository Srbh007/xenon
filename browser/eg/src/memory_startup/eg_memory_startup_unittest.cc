// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the pure startup memory rules: the GPU discardable limit
// switch and the restore cap. No browser is needed.

#include "base/command_line.h"
#include "chrome/browser/eg/memory_startup/eg_gpu_switches.h"
#include "chrome/browser/eg/memory_startup/eg_restore_policy.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "gpu/command_buffer/service/gpu_switches.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::memory_startup {
namespace {

// The switch is added with 64 MB when it is absent.
TEST(EgMemoryStartupTest, AppendsGpuDiscardableLimit) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  AppendGpuMemorySwitches(&command_line);
  EXPECT_EQ(command_line.GetSwitchValueASCII(
                switches::kForceGpuMemDiscardableLimitMb),
            "64");
  EXPECT_EQ(kGpuDiscardableLimitMb, 64);
}

// A value the user passed wins.
TEST(EgMemoryStartupTest, KeepsUserGpuDiscardableLimit) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  command_line.AppendSwitchASCII(switches::kForceGpuMemDiscardableLimitMb,
                                 "128");
  AppendGpuMemorySwitches(&command_line);
  EXPECT_EQ(command_line.GetSwitchValueASCII(
                switches::kForceGpuMemDiscardableLimitMb),
            "128");
}

// Calling twice adds the switch once with the same value.
TEST(EgMemoryStartupTest, AppendIsIdempotent) {
  base::CommandLine command_line(base::CommandLine::NO_PROGRAM);
  AppendGpuMemorySwitches(&command_line);
  AppendGpuMemorySwitches(&command_line);
  EXPECT_EQ(command_line.GetSwitchValueASCII(
                switches::kForceGpuMemDiscardableLimitMb),
            "64");
  EXPECT_EQ(command_line.GetSwitches().size(), 1u);
}

// nullptr is ignored.
TEST(EgMemoryStartupTest, NullCommandLineIsIgnored) {
  AppendGpuMemorySwitches(nullptr);
}

// The awake cap is clamped to 2..30.
TEST(EgMemoryStartupTest, ClampsAwakeCap) {
  EXPECT_EQ(ClampAwakeCap(-5), 2u);
  EXPECT_EQ(ClampAwakeCap(0), 2u);
  EXPECT_EQ(ClampAwakeCap(1), 2u);
  EXPECT_EQ(ClampAwakeCap(2), 2u);
  EXPECT_EQ(ClampAwakeCap(6), 6u);
  EXPECT_EQ(ClampAwakeCap(30), 30u);
  EXPECT_EQ(ClampAwakeCap(31), 30u);
  EXPECT_EQ(ClampAwakeCap(1000), 30u);
}

// Without Local State, or without the pref registered, the default applies.
TEST(EgMemoryStartupTest, DefaultWithoutPref) {
  EXPECT_EQ(MaxRestoredTabsToLoad(nullptr), 6u);
  TestingPrefServiceSimple local_state;
  EXPECT_EQ(MaxRestoredTabsToLoad(&local_state), 6u);
}

// The registered pref is read and clamped.
TEST(EgMemoryStartupTest, ReadsAwakeCapPref) {
  TestingPrefServiceSimple local_state;
  local_state.registry()->RegisterIntegerPref(
      pref_names::kMemoryAwakeCap, pref_names::kMemoryAwakeCapDefault);
  EXPECT_EQ(MaxRestoredTabsToLoad(&local_state), 6u);
  local_state.SetInteger(pref_names::kMemoryAwakeCap, 12);
  EXPECT_EQ(MaxRestoredTabsToLoad(&local_state), 12u);
  local_state.SetInteger(pref_names::kMemoryAwakeCap, 1);
  EXPECT_EQ(MaxRestoredTabsToLoad(&local_state), 2u);
  local_state.SetInteger(pref_names::kMemoryAwakeCap, 99);
  EXPECT_EQ(MaxRestoredTabsToLoad(&local_state), 30u);
}

}  // namespace
}  // namespace eg::memory_startup
