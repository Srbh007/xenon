// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Pure helpers of the Shields daily counter (B6-D19). No profile, no prefs:
// the dicts are what eg.shields.daily_blocked holds.

#include "chrome/browser/eg/shields/net/eg_shields_daily.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::shields::daily {
namespace {

// Local time `hour`:00 on 2027-01-10 (any zone: the helpers use local dates).
base::Time Jan10At(int hour) {
  base::Time::Exploded exploded = {};
  exploded.year = 2027;
  exploded.month = 1;
  exploded.day_of_month = 10;
  exploded.hour = hour;
  base::Time time;
  EXPECT_TRUE(base::Time::FromLocalExploded(exploded, &time));
  return time;
}

TEST(EgShieldsDailyTest, DateKeyIsLocalDate) {
  EXPECT_EQ(DateKey(Jan10At(0)), "2027-01-10");
  EXPECT_EQ(DateKey(Jan10At(23)), "2027-01-10");
}

TEST(EgShieldsDailyTest, DateKeysOldestFirstAcrossMonthAndYear) {
  const std::vector<std::string> keys = DateKeys(Jan10At(0), 8);
  ASSERT_EQ(keys.size(), 8u);
  EXPECT_EQ(keys.front(), "2027-01-03");
  EXPECT_EQ(keys.back(), "2027-01-10");

  base::Time::Exploded exploded = {};
  exploded.year = 2027;
  exploded.month = 1;
  exploded.day_of_month = 2;
  exploded.hour = 1;
  base::Time jan2;
  ASSERT_TRUE(base::Time::FromLocalExploded(exploded, &jan2));
  const std::vector<std::string> wrapped = DateKeys(jan2, 3);
  EXPECT_EQ(wrapped, (std::vector<std::string>{"2026-12-31", "2027-01-01",
                                               "2027-01-02"}));
}

TEST(EgShieldsDailyTest, DateKeysClampsDays) {
  EXPECT_EQ(DateKeys(Jan10At(12), 0).size(), 1u);
  EXPECT_EQ(DateKeys(Jan10At(12), 100).size(),
            static_cast<size_t>(kDailyDaysKept));
}

TEST(EgShieldsDailyTest, AddBlockedAddsAndSaturates) {
  base::DictValue dict;
  AddBlocked(dict, "2027-01-10", 3);
  AddBlocked(dict, "2027-01-10", 4);
  EXPECT_EQ(dict.FindInt("2027-01-10"), 7);

  dict.Set("2027-01-09", std::numeric_limits<int>::max() - 1);
  AddBlocked(dict, "2027-01-09", 10);
  EXPECT_EQ(dict.FindInt("2027-01-09"), std::numeric_limits<int>::max());

  // A negative or non-int entry (a hand-edited prefs file) starts from 0.
  dict.Set("2027-01-08", -5);
  AddBlocked(dict, "2027-01-08", 2);
  EXPECT_EQ(dict.FindInt("2027-01-08"), 2);
  dict.Set("2027-01-07", "x");
  AddBlocked(dict, "2027-01-07", 1);
  EXPECT_EQ(dict.FindInt("2027-01-07"), 1);
}

TEST(EgShieldsDailyTest, Last7DaysOldestFirstWithGaps) {
  base::DictValue dict;
  dict.Set("2027-01-04", 1);   // oldest shown day
  dict.Set("2027-01-03", 99);  // 8th day back: kept, not shown
  dict.Set("2027-01-07", 5);
  dict.Set("2027-01-10", 2);  // today
  dict.Set("2027-01-09", -3);  // bad entry reads as 0
  EXPECT_EQ(Last7Days(dict, Jan10At(18)),
            (std::vector<uint32_t>{1, 0, 0, 5, 0, 0, 2}));
  EXPECT_EQ(LastDays(dict, Jan10At(18), 2), (std::vector<uint32_t>{0, 2}));
  EXPECT_EQ(Last7Days(base::DictValue(), Jan10At(18)),
            std::vector<uint32_t>(7, 0u));
}

TEST(EgShieldsDailyTest, PruneKeepsLastEightDays) {
  base::DictValue dict;
  dict.Set("2027-01-10", 1);
  dict.Set("2027-01-03", 2);  // 8th day: kept
  dict.Set("2027-01-02", 3);  // 9th day: removed
  dict.Set("2026-12-01", 4);
  dict.Set("2027-01-11", 5);  // future (clock moved back): removed
  dict.Set("garbage", 6);
  dict.Set("2027-01-05", "text");  // not an int: removed
  Prune(dict, Jan10At(9));
  EXPECT_EQ(dict.size(), 2u);
  EXPECT_EQ(dict.FindInt("2027-01-10"), 1);
  EXPECT_EQ(dict.FindInt("2027-01-03"), 2);
}

}  // namespace
}  // namespace eg::shields::daily
