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

SleepCandidate TabS(int id, uint64_t mb, int hidden_s) {
  SleepCandidate c;
  c.id = id;
  c.bytes = mb * kMB;
  c.hidden_for = base::Seconds(hidden_s);
  return c;
}

SleepCandidate Tab(int id, uint64_t mb, int hidden_min) {
  return TabS(id, mb, hidden_min * 60);
}

SleepCandidate Unfocused(SleepCandidate c) {
  c.in_focused_window = false;
  return c;
}

SleepCandidate Background(SleepCandidate c) {
  c.opened_in_background = true;
  return c;
}

// Why a helper: every test sets the same fields. The defaults of build 6
// (D13): budget 750 MB, idle 5 min, unfocused 2 min, no awake cap here.
BudgetInput Input(uint64_t total_mb, uint64_t budget_mb, bool enabled = true) {
  BudgetInput in;
  in.total_bytes = total_mb * kMB;
  in.budget_bytes = budget_mb * kMB;
  in.budget_enabled = enabled;
  in.idle_limit = base::Minutes(5);
  in.unfocused_limit = base::Minutes(2);
  return in;
}

BudgetInput CapInput(size_t awake_count, size_t awake_cap) {
  BudgetInput in = Input(400, 750);
  in.awake_count = awake_count;
  in.awake_cap = awake_cap;
  return in;
}

// Under the budget only idle tabs sleep.
TEST(EgMemoryBudgetTest, UnderBudgetSleepsOnlyIdleTabs) {
  BudgetInput in = Input(600, 750);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 100, 3), Tab(2, 100, 20)}),
            std::vector<int>({2}));
}

// Over the budget the least recently used tabs sleep until it fits (F45).
TEST(EgMemoryBudgetTest, OverBudgetSleepsLeastRecentlyUsedFirst) {
  BudgetInput in = Input(1100, 750);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 200, 1), Tab(2, 200, 4),
                                 Tab(3, 200, 3)}),
            std::vector<int>({2, 3}));
}

// With the budget off only the idle rule applies.
TEST(EgMemoryBudgetTest, BudgetOffIgnoresTotal) {
  BudgetInput in = Input(4000, 750, /*enabled=*/false);
  EXPECT_TRUE(PickTabsToSleep(in, {Tab(1, 500, 2)}).empty());
}

// D13: a tab of a non-focused window sleeps after 2 minutes, a tab of the
// focused window after 5.
TEST(EgMemoryBudgetTest, UnfocusedWindowUsesShorterLimit) {
  BudgetInput in = Input(400, 750);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 50, 3), Unfocused(Tab(2, 50, 3)),
                                 Unfocused(Tab(3, 50, 1)), Tab(4, 50, 6)}),
            std::vector<int>({4, 2}));
}

// The unfocused limit never makes a tab sleep later than the idle limit
// (on battery the idle limit of 2 minutes can be the shorter one).
TEST(EgMemoryBudgetTest, UnfocusedLimitNeverLongerThanIdleLimit) {
  BudgetInput in = Input(400, 750);
  in.idle_limit = base::Minutes(2);
  in.unfocused_limit = base::Minutes(10);
  EXPECT_EQ(PickTabsToSleep(in, {Unfocused(Tab(1, 50, 3))}),
            std::vector<int>({1}));
}

// D13: over the awake cap the least recently used tabs sleep until the cap
// is met.
TEST(EgMemoryBudgetTest, AwakeCapSleepsLeastRecentlyUsedBeyondCap) {
  BudgetInput in = CapInput(/*awake_count=*/9, /*awake_cap=*/6);
  EXPECT_EQ(PickTabsToSleep(in, {TabS(1, 50, 40), TabS(2, 50, 200),
                                 TabS(3, 50, 90), TabS(4, 50, 60),
                                 TabS(5, 50, 120)}),
            std::vector<int>({2, 5, 3}));
}

// At or under the cap the cap rule picks nothing.
TEST(EgMemoryBudgetTest, AwakeCapNotReachedPicksNothing) {
  EXPECT_TRUE(PickTabsToSleep(CapInput(6, 6), {TabS(1, 50, 200)}).empty());
  EXPECT_TRUE(PickTabsToSleep(CapInput(3, 6), {TabS(1, 50, 200)}).empty());
}

// Idle tabs count toward the cap: they leave the awake set first.
TEST(EgMemoryBudgetTest, IdleTabsCountTowardCap) {
  BudgetInput in = CapInput(/*awake_count=*/8, /*awake_cap=*/6);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 50, 10), TabS(2, 50, 60),
                                 TabS(3, 50, 45)}),
            std::vector<int>({1, 2}));
}

// The cap and budget rules skip tabs hidden under 30 s.
TEST(EgMemoryBudgetTest, CapAndBudgetNeedThirtySecondsHidden) {
  BudgetInput cap = CapInput(/*awake_count=*/10, /*awake_cap=*/6);
  EXPECT_EQ(PickTabsToSleep(cap, {TabS(1, 50, 29), TabS(2, 50, 30)}),
            std::vector<int>({2}));
  BudgetInput budget = Input(2000, 750);
  EXPECT_EQ(PickTabsToSleep(budget, {TabS(1, 300, 10), TabS(2, 300, 31)}),
            std::vector<int>({2}));
}

// D13: a tab opened in the background over the cap sleeps first, even if
// hidden under 30 s; never while under the cap.
TEST(EgMemoryBudgetTest, BackgroundTabOverCapSleepsFirst) {
  BudgetInput in = CapInput(/*awake_count=*/7, /*awake_cap=*/6);
  EXPECT_EQ(PickTabsToSleep(in, {TabS(1, 50, 299),
                                 Background(TabS(2, 50, 3))}),
            std::vector<int>({2}));
  EXPECT_TRUE(
      PickTabsToSleep(CapInput(6, 6), {Background(TabS(1, 50, 3))}).empty());
}

// A recently woken tab is skipped by the idle and budget rules but not by
// the awake cap.
TEST(EgMemoryBudgetTest, RecentlyWokenTabOnlySleepsForCap) {
  SleepCandidate woken = Tab(1, 300, 10);
  woken.recently_woken = true;
  BudgetInput idle_and_budget = Input(2000, 750);
  EXPECT_TRUE(PickTabsToSleep(idle_and_budget, {woken}).empty());
  BudgetInput cap = CapInput(/*awake_count=*/7, /*awake_cap=*/6);
  EXPECT_EQ(PickTabsToSleep(cap, {woken}), std::vector<int>({1}));
}

// The cap rule and the budget rule share max_sleeps.
TEST(EgMemoryBudgetTest, CapRuleRespectsMaxSleeps) {
  BudgetInput in = CapInput(/*awake_count=*/20, /*awake_cap=*/6);
  in.max_sleeps = 3;
  EXPECT_EQ(PickTabsToSleep(in, {TabS(1, 50, 40), TabS(2, 50, 50),
                                 TabS(3, 50, 60), TabS(4, 50, 70)})
                .size(),
            3u);
}

// A large overrun sleeps at most max_sleeps tabs per tick.
TEST(EgMemoryBudgetTest, CapsSleepsPerTick) {
  BudgetInput in = Input(8000, 750);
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
  EXPECT_EQ(IdleLimit(5, 2, /*on_battery=*/false), base::Minutes(5));
  EXPECT_EQ(IdleLimit(5, 2, /*on_battery=*/true), base::Minutes(2));
  EXPECT_EQ(IdleLimit(1, 2, /*on_battery=*/true), base::Minutes(1));
  EXPECT_EQ(IdleLimit(0, 0, /*on_battery=*/true), base::Minutes(1));
}

// D13: on battery (2 min) a focused-window tab hidden 3 minutes sleeps.
TEST(EgMemoryBudgetTest, BatteryLimitSleepsAfterTwoMinutes) {
  BudgetInput in = Input(400, 750);
  in.idle_limit = IdleLimit(5, 2, /*on_battery=*/true);
  EXPECT_EQ(PickTabsToSleep(in, {Tab(1, 50, 3), Tab(2, 50, 1)}),
            std::vector<int>({1}));
}

TEST(EgMemoryBudgetTest, ClampsPrefs) {
  EXPECT_EQ(ClampBudgetMb(100), 512);
  EXPECT_EQ(ClampBudgetMb(100000), 8192);
  EXPECT_EQ(ClampHoverWakeMs(-1), 0);
  EXPECT_EQ(ClampHoverWakeMs(300), 300);
  EXPECT_EQ(ClampAwakeCap(0), 2);
  EXPECT_EQ(ClampAwakeCap(6), 6);
  EXPECT_EQ(ClampAwakeCap(99), 30);
  EXPECT_EQ(ClampUnfocusedSleepMinutes(0), 1);
  EXPECT_EQ(ClampUnfocusedSleepMinutes(2), 2);
  EXPECT_EQ(ClampUnfocusedSleepMinutes(500), 60);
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
