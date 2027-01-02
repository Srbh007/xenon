// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Default EgShieldsStats (P3-17, B6 R6): the Shields network blocker's
// counts. See eg_shields_stats.h.

#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"

#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"

namespace eg {

namespace {

class BlockerShieldsStats : public EgShieldsStats {
 public:
  BlockerShieldsStats() = default;
  BlockerShieldsStats(const BlockerShieldsStats&) = delete;
  BlockerShieldsStats& operator=(const BlockerShieldsStats&) = delete;
  ~BlockerShieldsStats() override = default;

  bool IsAvailable() const override {
    return shields::IsBlockedCountAvailable();
  }
  uint32_t GetBlockedTotal(const Profile* profile) const override {
    return shields::GetProfileBlockedTotal(profile);
  }
  uint32_t GetBlockedCount(const Profile* profile,
                           const std::string& origin) const override {
    return shields::GetSiteBlockedCount(profile, origin);
  }
  std::vector<uint32_t> GetDailyBlocked(const Profile* profile,
                                        int days) const override {
    return shields::GetDailyBlocked(profile, days);
  }
  uint32_t GetWeekBlocked(const Profile* profile) const override {
    return shields::GetWeekBlocked(profile);
  }
};

}  // namespace

EgShieldsStats::~EgShieldsStats() = default;

std::unique_ptr<EgShieldsStats> CreateDefaultShieldsStats() {
  return std::make_unique<BlockerShieldsStats>();
}

}  // namespace eg
