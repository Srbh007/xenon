// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) quick profile switcher (P2-17, DM2): ranks profiles against the
// typed search text, so a profile opens with two letters and Enter even with
// 50 profiles. Pure logic only (no profiles, no UI), so it is unit tested
// without a browser.

#ifndef CHROME_BROWSER_EG_SWITCHER_EG_SWITCHER_MATCH_H_
#define CHROME_BROWSER_EG_SWITCHER_EG_SWITCHER_MATCH_H_

#include <string>
#include <string_view>
#include <vector>

namespace eg::switcher {

// What the search looks at for one profile: its name and its EgProfileMeta
// group (architecture section 4.1; empty when the profile has none).
struct MatchCandidate {
  std::u16string name;
  std::u16string group;
};

// Returns the indexes into `candidates` that match `query`, best first.
// Matching ignores case and surrounding spaces. Order of the tiers: the name
// starts with the query, then a word of the name starts with it, then the
// group starts with it (or a word of it does), then the name contains it,
// then the group contains it. Inside a tier the input order is kept, so the
// caller's display order decides ties. An empty query returns every index in
// input order.
std::vector<size_t> RankMatches(const std::vector<MatchCandidate>& candidates,
                                std::u16string_view query);

}  // namespace eg::switcher

#endif  // CHROME_BROWSER_EG_SWITCHER_EG_SWITCHER_MATCH_H_
