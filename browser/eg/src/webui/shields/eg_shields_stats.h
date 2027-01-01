// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Blocked-request counts for chrome://eg-shields (P3-17). The network
// blocker (P3-06, lane p5/shields-net) owns the counting; the page reads it
// only through this interface, so the page builds and works before the
// blocker lands (it then says counts are not available).

#ifndef CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_
#define CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_

#include <cstdint>
#include <memory>
#include <string>

class Profile;

namespace eg {

class EgShieldsStats {
 public:
  virtual ~EgShieldsStats() = default;

  // False while no blocker reports counts; the counts below are 0 then.
  virtual bool IsAvailable() const = 0;
  // Requests blocked in `profile` since the browser started.
  virtual uint32_t GetBlockedTotal(const Profile* profile) const = 0;
  // Requests blocked on pages of `origin` (serialized) in `profile`.
  virtual uint32_t GetBlockedCount(const Profile* profile,
                                   const std::string& origin) const = 0;
};

// Until the network blocker provides its counter, this source reports
// "not available" and zero counts.
std::unique_ptr<EgShieldsStats> CreateDefaultShieldsStats();

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_STATS_H_
