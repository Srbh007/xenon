// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the RAM meter text (P3-16).

#include "chrome/browser/eg/ram_meter/eg_memory_meter.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace eg::ram_meter {

TEST(EgMemoryMeterTest, FormatsGigabytesWithOneDecimal) {
  EXPECT_EQ(FormatGigabytes(0), u"0.0 GB");
  // 0.9 GiB.
  EXPECT_EQ(FormatGigabytes(943718), u"0.9 GB");
  // 3.2 GiB.
  EXPECT_EQ(FormatGigabytes(3355443), u"3.2 GB");
}

TEST(EgMemoryMeterTest, TooltipNamesSavedOnlyWhenKnown) {
  MemoryReading reading;
  reading.total_private_kb = 943718;
  std::u16string tip = FormatMeterTooltip(reading);
  EXPECT_NE(tip.find(u"0.9 GB"), std::u16string::npos);
  EXPECT_EQ(tip.find(u"saved"), std::u16string::npos);

  reading.saved_kb = 3355443;
  tip = FormatMeterTooltip(reading);
  EXPECT_NE(tip.find(u"3.2 GB saved by sleeping tabs"), std::u16string::npos);
}

TEST(EgMemoryMeterTest, AccessibleNameBeforeAndAfterReading) {
  EXPECT_EQ(FormatMeterAccessibleName(std::nullopt), u"Memory use");
  MemoryReading reading;
  reading.total_private_kb = 943718;
  EXPECT_EQ(FormatMeterAccessibleName(reading), u"Memory use 0.9 GB");
}

}  // namespace eg::ram_meter
