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
#include <limits>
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
// D13: awake tabs across all profiles, 2 to 30 (same range as
// eg::pref_names::kMemoryAwakeCap{Min,Max}; EgMemoryPolicy asserts it).
inline constexpr int kAwakeCapMin = 2;
inline constexpr int kAwakeCapMax = 30;
// D13: idle minutes for tabs of a window that is not the focused one.
inline constexpr int kUnfocusedSleepMinutesMin = 1;
inline constexpr int kUnfocusedSleepMinutesMax = 60;
// Why 30 s: a tab the user just left must not sleep at once for the awake
// cap or the budget; Chromium's urgent discards use a similar guard.
inline constexpr base::TimeDelta kMinHiddenForCap = base::Seconds(30);
// Why a cap: a large budget overrun must not discard a burst of tabs in one
// tick; the next tick (10 s later) continues with fresh numbers.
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
  // False for a tab of a window that is not the focused one: it uses
  // BudgetInput::unfocused_limit instead of idle_limit.
  bool in_focused_window = true;
  // D13: never visible, finished its first load while over the awake cap.
  // The awake-cap rule sleeps it first, even if hidden under 30 s.
  bool opened_in_background = false;
  // Woke from sleep less than the idle time ago (hover-wake or a click).
  // Why: the idle and budget rules skip it so a hover-woken tab is not slept
  // again at once; the awake-cap rule still applies (HiddenFor() counts from
  // the wake, so the 30 s guard covers it).
  bool recently_woken = false;
};

struct BudgetInput {
  // Private memory of every browser process together.
  uint64_t total_bytes = 0;
  uint64_t budget_bytes = 0;
  bool budget_enabled = true;
  // Tabs hidden at least this long sleep even under the budget.
  base::TimeDelta idle_limit;
  // The same for tabs of a non-focused window; the shorter of the two
  // applies to them. Max() = no separate limit.
  base::TimeDelta unfocused_limit = base::TimeDelta::Max();
  // D13: awake tabs now (live main frame, not discarded, visible ones
  // included) and the most that may stay awake across all profiles.
  size_t awake_count = 0;
  size_t awake_cap = std::numeric_limits<size_t>::max();
  // The awake-cap and budget rules only pick tabs hidden at least this long.
  base::TimeDelta min_hidden_for_cap = kMinHiddenForCap;
  size_t max_sleeps = kMaxSleepsPerTick;
};

// Returns the ids of the tabs to sleep, at most `max_sleeps`, in this order:
// (1) every idle tab (hidden past its idle or unfocused limit), least
// recently used first; (2) while awake tabs stay over the awake cap, first
// the tabs opened in the background, then the least recently used tabs
// hidden at least min_hidden_for_cap; (3) while the total stays over the
// budget, more least recently used tabs hidden that long (F45).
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
int ClampAwakeCap(int cap);
int ClampUnfocusedSleepMinutes(int minutes);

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
