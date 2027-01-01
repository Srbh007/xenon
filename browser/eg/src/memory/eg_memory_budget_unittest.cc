// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the pure RAM budget and cache cap rules.

#include "chrome/browser/eg/memory/eg_memory_budget.h"

#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace eg::memory {
namespace {

constexpr uint64_t kMB = 1024 * 1024;

SleepCandidate Tab(int id, uint64_t mb, int hidden_min) {
  SleepCandidate c;
  c.id = id;
  c.bytes = mb * kMB;
  c.hidden_for = base::Minutes(hidden_min);
  return c;
}

// Why a helper: every test sets the same four fields.
BudgetInput Input(uint64_t total_mb, uint64_t budget_mb, bool enabled = true) {
  BudgetInput in;
  in.total_bytes = total_mb * kMB;
  in.budget_bytes = budget_mb * kMB;
  in.budget_enabled = enabled;
  in.idle_limit = base::Minutes(15);
  return in;
}

// Under the budget only idle tabs sleep.
TEST(EgMemoryBudgetTest, UnderBudgetSleepsOnlyIdleTabs) {
  BudgetInput in = Input(600, 1024);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 100, 3), Tab(2, 100, 20)}),
            std::vector<int>({2}));
}

// Over the budget the least recently used tabs sleep until it fits (F45).
TEST(EgMemoryBudgetTest, OverBudgetSleepsLeastRecentlyUsedFirst) {
  BudgetInput in = Input(1300, 1024);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 200, 2), Tab(2, 200, 9),
                                 Tab(3, 200, 5)}),
            std::vector<int>({2, 3}));
}

// With the budget off only the idle rule applies.
TEST(EgMemoryBudgetTest, BudgetOffIgnoresTotal) {
  BudgetInput in = Input(4000, 1024, /*enabled=*/false);
  EXPECT_TRUE(PickTabsToSleep(in, {Tab(1, 500, 2)}).empty());
}

// A large overrun sleeps at most max_sleeps tabs per tick.
TEST(EgMemoryBudgetTest, CapsSleepsPerTick) {
  BudgetInput in = Input(8000, 512);
  in.max_sleeps = 2;
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 10, 1), Tab(2, 10, 2), Tab(3, 10, 3)})
                .size(),
            2u);
}

// A tab woken from sleep counts as unused only since it woke.
TEST(EgMemoryBudgetTest, HiddenForUsesLaterOfVisibleAndWake) {
  const base::TimeTicks now = base::TimeTicks() + base::Hours(2);
  EXPECT_EQ(HiddenFor(now, now - base::Minutes(60), now - base::Minutes(1)),
            base::Minutes(1));
  EXPECT_EQ(HiddenFor(now, now - base::Minutes(5), base::TimeTicks()),
            base::Minutes(5));
  EXPECT_EQ(HiddenFor(now, now + base::Minutes(1), base::TimeTicks()),
            base::TimeDelta());
}

// The budget step pauses when nothing is left to sleep, and resumes only
// below 90% of the budget.
TEST(EgMemoryBudgetTest, BudgetExhaustedHysteresis) {
  const uint64_t budget = 1000 * kMB;
  EXPECT_TRUE(UpdateBudgetExhausted(false, 1200 * kMB, budget, 0));
  EXPECT_FALSE(UpdateBudgetExhausted(false, 1200 * kMB, budget, 2));
  // Still paused at 95% and while over budget with new candidates.
  EXPECT_TRUE(UpdateBudgetExhausted(true, 950 * kMB, budget, 3));
  EXPECT_TRUE(UpdateBudgetExhausted(true, 1200 * kMB, budget, 3));
  // Resumes below 90%.
  EXPECT_FALSE(UpdateBudgetExhausted(true, 850 * kMB, budget, 0));
}

// DM11: on battery the shorter idle time applies.
TEST(EgMemoryBudgetTest, BatteryUsesShorterIdleTime) {
  EXPECT_EQ(IdleLimit(15, 5, /*on_battery=*/false), base::Minutes(15));
  EXPECT_EQ(IdleLimit(15, 5, /*on_battery=*/true), base::Minutes(5));
  EXPECT_EQ(IdleLimit(3, 5, /*on_battery=*/true), base::Minutes(3));
  EXPECT_EQ(IdleLimit(0, 0, /*on_battery=*/true), base::Minutes(1));
}

TEST(EgMemoryBudgetTest, ClampsPrefs) {
  EXPECT_EQ(ClampBudgetMb(100), 512);
  EXPECT_EQ(ClampBudgetMb(100000), 8192);
  EXPECT_EQ(ClampHoverWakeMs(-1), 0);
  EXPECT_EQ(ClampHoverWakeMs(300), 300);
}

// F50: 40 MB per profile, and 2 GB shared when there are many profiles.
TEST(EgMemoryBudgetTest, HttpCacheCap) {
  EXPECT_EQ(HttpCacheCapBytes(0, 40, 2048, 20), static_cast<int>(40 * kMB));
  EXPECT_EQ(HttpCacheCapBytes(0, 40, 2048, 64), static_cast<int>(32 * kMB));
  EXPECT_EQ(HttpCacheCapBytes(static_cast<int>(10 * kMB), 40, 2048, 1),
            static_cast<int>(10 * kMB));
  EXPECT_EQ(HttpCacheCapBytes(0, 40, 2048, 0), static_cast<int>(40 * kMB));
}

}  // namespace
}  // namespace eg::memory
