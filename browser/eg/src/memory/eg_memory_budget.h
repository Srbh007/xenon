// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon RAM budget rules (P3-11, P3-13, P3-14) as pure functions: which
// tabs sleep, the idle time on mains or battery, and the disk cache cap.
// No browser dependencies, so the unit test runs without a browser.

#ifndef CHROME_BROWSER_EG_MEMORY_EG_MEMORY_BUDGET_H_
#define CHROME_BROWSER_EG_MEMORY_EG_MEMORY_BUDGET_H_

#include <cstddef>
#include <cstdint>
#include <vector>

#include "base/time/time.h"

namespace eg::memory {

// F44: the budget can be set from 512 MB to 8 GB.
inline constexpr int kBudgetMbMin = 512;
inline constexpr int kBudgetMbMax = 8192;
// Idle minutes before a tab sleeps: 1 minute to 1 day.
inline constexpr int kSleepMinutesMin = 1;
inline constexpr int kSleepMinutesMax = 24 * 60;
// Hover-wake delay: 0 (off) to 5 s.
inline constexpr int kHoverWakeMsMax = 5000;
// Why a cap: a large budget overrun must not discard a burst of tabs in one
// tick; the next tick (30 s later) continues with fresh numbers.
inline constexpr size_t kMaxSleepsPerTick = 8;

// One tab that already passed the never-sleep rules (pinned, audio, call,
// form text, keep awake; checked by EgMemoryPolicy).
struct SleepCandidate {
  // Caller's index for the tab.
  int id = 0;
  // Estimated private memory of the tab.
  uint64_t bytes = 0;
  // Time since the tab was last visible.
  base::TimeDelta hidden_for;
};

struct BudgetInput {
  // Private memory of every browser process together.
  uint64_t total_bytes = 0;
  uint64_t budget_bytes = 0;
  bool budget_enabled = true;
  // Tabs hidden at least this long sleep even under the budget.
  base::TimeDelta idle_limit;
  size_t max_sleeps = kMaxSleepsPerTick;
};

// Returns the ids of the tabs to sleep, least recently used first (F45):
// every idle tab, then more tabs while the total stays over the budget.
std::vector<int> PickTabsToSleep(const BudgetInput& input,
                                 std::vector<SleepCandidate> candidates);

// Time a tab counts as unused: since it was last visible or last woke from
// sleep, whichever is later. Why the wake time: a tab woken by hover-wake
// reloads while hidden and must not count as idle since long before.
base::TimeDelta HiddenFor(base::TimeTicks now,
                          base::TimeTicks last_visibility_change,
                          base::TimeTicks last_wake);

// True while the budget step should pause: every tab that may sleep is
// already asleep and the total is still over budget (the shared processes of
// many profiles). Without the pause each newly hidden tab would sleep after
// 1 minute and reload on return. The pause ends when the total drops below
// 90% of the budget; until then only the idle rule applies.
bool UpdateBudgetExhausted(bool was_exhausted,
                           uint64_t total_bytes,
                           uint64_t budget_bytes,
                           size_t awake_candidates);

// Clamps a pref value into its allowed range.
int ClampBudgetMb(int mb);
int ClampSleepMinutes(int minutes);
int ClampHoverWakeMs(int ms);

// DM11: on battery the shorter of the two idle times applies.
base::TimeDelta IdleLimit(int idle_sleep_min,
                          int battery_sleep_min,
                          bool on_battery);

// F50: HTTP cache size in bytes for one profile. The per-profile cap, or an
// equal share of the total cap when there are many profiles, whichever is
// smaller; never above Chromium's own size (`chromium_bytes`, 0 = auto).
int HttpCacheCapBytes(int chromium_bytes,
                      int profile_cache_mb,
                      int total_cache_mb,
                      size_t profile_count);

}  // namespace eg::memory

#endif  // CHROME_BROWSER_EG_MEMORY_EG_MEMORY_BUDGET_H_
