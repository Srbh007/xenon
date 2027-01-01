// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Default EgShieldsStats (P3-17): no counter yet. See eg_shields_stats.h.

#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"

namespace eg {

namespace {

class NoShieldsStats : public EgShieldsStats {
 public:
  bool IsAvailable() const override { return false; }
  uint32_t GetBlockedTotal(const Profile* profile) const override { return 0; }
  uint32_t GetBlockedCount(const Profile* profile,
                           const std::string& origin) const override {
    return 0;
  }
};

}  // namespace

std::unique_ptr<EgShieldsStats> CreateDefaultShieldsStats() {
  return std::make_unique<NoShieldsStats>();
}

}  // namespace eg
