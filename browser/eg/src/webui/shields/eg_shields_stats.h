// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Blocked-request counts for chrome://eg-shields (P3-17, B6 R6). The network
// blocker (//chrome/browser/eg/shields/net) owns the counting; the page reads
// it only through this interface, so the handler's tests can use a fake.

#ifndef CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_
#define CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Profile;

namespace eg {

class EgShieldsStats {
 public:
  virtual ~EgShieldsStats();

  // False while no blocker reports counts; the counts below are 0 then.
  virtual bool IsAvailable() const = 0;
  // Requests blocked in `profile` since the browser started.
  virtual uint32_t GetBlockedTotal(const Profile* profile) const = 0;
  // Requests blocked on pages of `origin` (serialized) in `profile`.
  virtual uint32_t GetBlockedCount(const Profile* profile,
                                   const std::string& origin) const = 0;
  // Requests blocked per day in `profile` for the last `days` days, oldest
  // first, today last (eg.shields.daily_blocked).
  virtual std::vector<uint32_t> GetDailyBlocked(const Profile* profile,
                                                int days) const = 0;
  // Requests blocked in `profile` in the last 7 days, today included.
  virtual uint32_t GetWeekBlocked(const Profile* profile) const = 0;
};

// The counts of the Shields network blocker (eg_shields_blocked_counter.h).
std::unique_ptr<EgShieldsStats> CreateDefaultShieldsStats();

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_
