// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the Google default decision and the engine id mapping
// (B6-D12, R4). Pure logic: no profile, no TemplateURLService.

#include <optional>

#include "chrome/browser/eg/search/eg_search_google_default.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::search {

TEST(EgSearchGoogleDefaultTest, SwitchesUntouchedDuckDuckGo) {
  EXPECT_TRUE(ShouldSwitchToGoogle(kDuckDuckGoPrepopulateId,
                                   /*user_chose=*/false,
                                   /*choice_screen_done=*/false));
}

TEST(EgSearchGoogleDefaultTest, KeepsDuckDuckGoTheUserChose) {
  EXPECT_FALSE(ShouldSwitchToGoogle(kDuckDuckGoPrepopulateId,
                                    /*user_chose=*/true,
                                    /*choice_screen_done=*/false));
  EXPECT_FALSE(ShouldSwitchToGoogle(kDuckDuckGoPrepopulateId,
                                    /*user_chose=*/false,
                                    /*choice_screen_done=*/true));
  EXPECT_FALSE(ShouldSwitchToGoogle(kDuckDuckGoPrepopulateId,
                                    /*user_chose=*/true,
                                    /*choice_screen_done=*/true));
}

TEST(EgSearchGoogleDefaultTest, KeepsEveryOtherEngine) {
  // Google already, Bing, Ecosia (101), a custom engine (0), no default (0).
  for (int id : {kGooglePrepopulateId, kBingPrepopulateId, 101, 0}) {
    EXPECT_FALSE(ShouldSwitchToGoogle(id, /*user_chose=*/false,
                                      /*choice_screen_done=*/false))
        << id;
  }
}

TEST(EgSearchGoogleDefaultTest, MapsEngineIds) {
  EXPECT_EQ(PrepopulateIdForEngine("google"), std::optional<int>(1));
  EXPECT_EQ(PrepopulateIdForEngine("bing"), std::optional<int>(3));
  EXPECT_EQ(PrepopulateIdForEngine("duckduckgo"), std::optional<int>(92));
}

TEST(EgSearchGoogleDefaultTest, RejectsUnknownEngineIds) {
  EXPECT_EQ(PrepopulateIdForEngine(""), std::nullopt);
  EXPECT_EQ(PrepopulateIdForEngine("Google"), std::nullopt);
  EXPECT_EQ(PrepopulateIdForEngine("ecosia"), std::nullopt);
}

}  // namespace eg::search
