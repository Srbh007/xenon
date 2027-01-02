// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Pure RAM budget and cache cap rules; see eg_memory_budget.h.

#include "chrome/browser/eg/memory/eg_memory_budget.h"

#include <algorithm>
#include <limits>

namespace eg::memory {

namespace {

constexpr int64_t kMiB = 1024 * 1024;
// Why these bounds: a cache under 1 MB is useless, and the prefs are typed by
// hand in Local State, so a wild value must not overflow.
constexpr int kProfileCacheMbMin = 1;
constexpr int kProfileCacheMbMax = 1024;
constexpr int kTotalCacheMbMin = 64;
constexpr int kTotalCacheMbMax = 64 * 1024;

}  // namespace

std::vector<int> PickTabsToSleep(const BudgetInput& input,
                                 std::vector<SleepCandidate> candidates) {
  // Why stable sort on hidden time: least recently used sleeps first, and
  // equal times keep the caller's order so the result is predictable.
  std::ranges::stable_sort(candidates, [](const SleepCandidate& a,
                                          const SleepCandidate& b) {
    return a.hidden_for > b.hidden_for;
  });
  std::vector<int> picked;
  std::vector<bool> taken(candidates.size(), false);
  uint64_t remaining = input.total_bytes;
  auto full = [&] { return picked.size() >= input.max_sleeps; };
  auto take = [&](size_t i) {
    picked.push_back(candidates[i].id);
    taken[i] = true;
    remaining -= std::min(remaining, candidates[i].bytes);
  };
  // Every picked tab was awake, so each pick lowers the awake count by one.
  // If a discard fails, the next tick counts the tab as awake again and
  // retries (Chromium's DiscardAttemptMarker then refuses it).
  auto over_cap = [&] {
    return input.awake_count > input.awake_cap &&
           input.awake_count - input.awake_cap > picked.size();
  };

  // (1) Idle tabs. Why the shorter limit: a non-focused window's tabs must
  // never sleep later than the focused window's.
  for (size_t i = 0; i < candidates.size() && !full(); ++i) {
    const SleepCandidate& c = candidates[i];
    if (c.recently_woken) {
      continue;
    }
    const base::TimeDelta limit =
        c.in_focused_window ? input.idle_limit
                            : std::min(input.idle_limit, input.unfocused_limit);
    if (c.hidden_for >= limit) {
      take(i);
    }
  }
  // (2a) D13: a tab opened in the background while over the cap sleeps right
  // after its first load.
  for (size_t i = 0; i < candidates.size() && !full() && over_cap(); ++i) {
    if (!taken[i] && candidates[i].opened_in_background) {
      take(i);
    }
  }
  // (2b) The awake cap, least recently used first.
  for (size_t i = 0; i < candidates.size() && !full() && over_cap(); ++i) {
    if (!taken[i] && candidates[i].hidden_for >= input.min_hidden_for_cap) {
      take(i);
    }
  }
  // (3) The budget, least recently used first.
  if (input.budget_enabled) {
    for (size_t i = 0; i < candidates.size() && !full() &&
                       remaining > input.budget_bytes;
         ++i) {
      if (!taken[i] && !candidates[i].recently_woken &&
          candidates[i].hidden_for >= input.min_hidden_for_cap) {
        take(i);
      }
    }
  }
  return picked;
}

base::TimeDelta HiddenFor(base::TimeTicks now,
                          base::TimeTicks last_visibility_change,
                          base::TimeTicks last_wake) {
  const base::TimeTicks since = std::max(last_visibility_change, last_wake);
  return now > since ? now - since : base::TimeDelta();
}

bool UpdateBudgetExhausted(bool was_exhausted,
                           uint64_t total_bytes,
                           uint64_t budget_bytes,
                           size_t awake_candidates) {
  // Why 90%: a gap below the budget stops the pause from flapping on and off
  // around the budget line.
  if (total_bytes < budget_bytes / 10 * 9) {
    return false;
  }
  if (total_bytes > budget_bytes && awake_candidates == 0) {
    return true;
  }
  return was_exhausted;
}

int ClampBudgetMb(int mb) {
  return std::clamp(mb, kBudgetMbMin, kBudgetMbMax);
}

int ClampSleepMinutes(int minutes) {
  return std::clamp(minutes, kSleepMinutesMin, kSleepMinutesMax);
}

int ClampHoverWakeMs(int ms) {
  return std::clamp(ms, 0, kHoverWakeMsMax);
}

int ClampAwakeCap(int cap) {
  return std::clamp(cap, kAwakeCapMin, kAwakeCapMax);
}

int ClampUnfocusedSleepMinutes(int minutes) {
  return std::clamp(minutes, kUnfocusedSleepMinutesMin,
                    kUnfocusedSleepMinutesMax);
}

base::TimeDelta IdleLimit(int idle_sleep_min,
                          int battery_sleep_min,
                          bool on_battery) {
  int minutes = ClampSleepMinutes(idle_sleep_min);
  if (on_battery) {
    // Why min: a battery time longer than the mains time must not make tabs
    // sleep later on battery.
    minutes = std::min(minutes, ClampSleepMinutes(battery_sleep_min));
  }
  return base::Minutes(minutes);
}

int HttpCacheCapBytes(int chromium_bytes,
                      int profile_cache_mb,
                      int total_cache_mb,
                      size_t profile_count) {
  const int64_t per_profile =
      std::clamp(profile_cache_mb, kProfileCacheMbMin, kProfileCacheMbMax) *
      kMiB;
  const int64_t total =
      std::clamp(total_cache_mb, kTotalCacheMbMin, kTotalCacheMbMax) * kMiB;
  const int64_t share =
      total / static_cast<int64_t>(std::max<size_t>(profile_count, 1));
  int64_t cap = std::max<int64_t>(std::min(per_profile, share), kMiB);
  if (chromium_bytes > 0) {
    cap = std::min<int64_t>(cap, chromium_bytes);
  }
  return static_cast<int>(
      std::min<int64_t>(cap, std::numeric_limits<int>::max()));
}

}  // namespace eg::memory
