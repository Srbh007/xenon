// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Per-profile daily blocked counts (B6-D19) for the NTP Shields card and
// chrome://eg-shields: profile pref eg.shields.daily_blocked, a dict of
// local dates ("2027-01-02") to the requests blocked that day; the last
// kDailyDaysKept days are kept. The pure helpers are unit tested; the
// profile glue keeps increments in memory (profile user data) and writes
// the pref at most once a minute and when the profile shuts down, so a page that
// blocks hundreds of requests costs one pref write, not hundreds.

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_DAILY_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_DAILY_H_

#include <cstdint>
#include <string>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"

class Profile;

namespace eg::shields::daily {

// Days kept in the pref (the NTP card and chrome://eg-shields show 7).
inline constexpr int kDailyDaysKept = 8;

// The local date of `time` as "YYYY-MM-DD".
std::string DateKey(base::Time time);

// The local dates of the `days` days ending with the day of `today`, oldest
// first, today last. `days` is clamped to 1..kDailyDaysKept.
std::vector<std::string> DateKeys(base::Time today, int days);

// Adds `n` to the count of `date` (saturating at the int maximum).
void AddBlocked(base::DictValue& dict, const std::string& date, uint32_t n);

// The counts of the `days` days ending with `today`, oldest first; 0 for a
// day with no entry. `days` is clamped to 1..kDailyDaysKept.
std::vector<uint32_t> LastDays(const base::DictValue& dict,
                               base::Time today,
                               int days);
std::vector<uint32_t> Last7Days(const base::DictValue& dict, base::Time today);

// Removes every entry that is not one of the last kDailyDaysKept days
// ending with `today` (older days, future days after a clock change, and
// malformed entries).
void Prune(base::DictValue& dict, base::Time today);

// Profile glue. UI thread only. Counts one blocked request for today in a
// regular profile (incognito and guest blocks are not written to disk).
void RecordBlocked(Profile* profile);

// The last `days` days of `profile` (its original profile for incognito),
// including increments not written yet; oldest first.
std::vector<uint32_t> GetDays(const Profile* profile, int days);

}  // namespace eg::shields::daily

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_DAILY_H_
