// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the quick profile switcher ranking (P2-17, DM2).

#include "chrome/browser/eg/switcher/eg_switcher_match.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace eg::switcher {

namespace {

std::vector<MatchCandidate> Candidates() {
  return {
      {u"Personal", u""},           // 0
      {u"Office", u"Work"},         // 1
      {u"Client - Offshore", u""},  // 2
      {u"Shopping", u"Home"},       // 3
      {u"Coffee club", u""},        // 4
      {u"Testing", u"Office lab"},  // 5
  };
}

}  // namespace

TEST(EgSwitcherMatchTest, EmptyQueryKeepsEveryProfileInOrder) {
  EXPECT_EQ(RankMatches(Candidates(), u""),
            (std::vector<size_t>{0, 1, 2, 3, 4, 5}));
  EXPECT_EQ(RankMatches(Candidates(), u"   "),
            (std::vector<size_t>{0, 1, 2, 3, 4, 5}));
}

TEST(EgSwitcherMatchTest, TwoLettersPutTheNamePrefixFirst) {
  // DM2: "of" + Enter opens Office, ahead of a word match and a group match.
  const std::vector<size_t> ranked = RankMatches(Candidates(), u"of");
  ASSERT_FALSE(ranked.empty());
  EXPECT_EQ(ranked.front(), 1u);
  EXPECT_EQ(ranked, (std::vector<size_t>{1, 2, 5, 4}));
}

TEST(EgSwitcherMatchTest, IgnoresCaseAndSpaces) {
  EXPECT_EQ(RankMatches(Candidates(), u"  OFFICE "),
            (std::vector<size_t>{1, 5}));
}

TEST(EgSwitcherMatchTest, GroupMatchesComeAfterNameWordMatches) {
  // "wo" is only in Office's group "Work".
  EXPECT_EQ(RankMatches(Candidates(), u"wo"), (std::vector<size_t>{1}));
  // "ho" starts Home (group of Shopping) and sits inside "Offshore".
  EXPECT_EQ(RankMatches(Candidates(), u"ho"), (std::vector<size_t>{3, 2}));
}

TEST(EgSwitcherMatchTest, NoMatchGivesAnEmptyList) {
  EXPECT_TRUE(RankMatches(Candidates(), u"zz").empty());
  EXPECT_TRUE(RankMatches({}, u"a").empty());
}

TEST(EgSwitcherMatchTest, EqualTiersKeepTheDisplayOrder) {
  const std::vector<MatchCandidate> same = {
      {u"Alpha two", u""}, {u"Alpha one", u""}, {u"alpha", u""}};
  EXPECT_EQ(RankMatches(same, u"al"), (std::vector<size_t>{0, 1, 2}));
}

}  // namespace eg::switcher
