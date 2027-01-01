// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the per-site Shields mode (P5-01): origin keys, the default, and
// that standard removes the entry.

#include "chrome/browser/eg/shields_ui/eg_shields_site_mode.h"

#include <utility>

#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::shields_ui {

class EgShieldsUiSiteModeTest : public testing::Test {
 protected:
  EgShieldsUiSiteModeTest() {
    prefs_.registry()->RegisterBooleanPref(eg::pref_names::kShieldsEnabled,
                                           true);
    prefs_.registry()->RegisterDictionaryPref(eg::pref_names::kShieldsSites);
  }

  TestingPrefServiceSimple prefs_;
};

TEST_F(EgShieldsUiSiteModeTest, KeysByOrigin) {
  EXPECT_EQ("https://shop.test", SiteKey(GURL("https://shop.test/a?b=1")));
  EXPECT_EQ("http://shop.test:8080", SiteKey(GURL("http://shop.test:8080/")));
  EXPECT_EQ("", SiteKey(GURL("chrome://settings")));
  EXPECT_FALSE(CanSetShieldsForUrl(GURL("file:///c:/a.html")));
}

TEST_F(EgShieldsUiSiteModeTest, DefaultsToStandard) {
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteMode(prefs_, GURL("https://shop.test/")));
  EXPECT_TRUE(IsShieldsEnabled(prefs_));
}

TEST_F(EgShieldsUiSiteModeTest, SavesAndClearsMode) {
  const GURL page("https://shop.test/p");
  SetSiteMode(prefs_, page, ShieldsMode::kOff);
  EXPECT_EQ(ShieldsMode::kOff, GetSiteMode(prefs_, page));
  // Another page of the same origin shares the mode.
  EXPECT_EQ(ShieldsMode::kOff,
            GetSiteMode(prefs_, GURL("https://shop.test/other")));
  const base::DictValue* site =
      prefs_.GetDict(eg::pref_names::kShieldsSites).FindDict("https://shop.test");
  ASSERT_TRUE(site);
  EXPECT_EQ("off", *site->FindString(kSiteModeKey));
  EXPECT_TRUE(site->Find(kSiteUpdatedAtKey));

  SetSiteMode(prefs_, page, ShieldsMode::kStrict);
  EXPECT_EQ(ShieldsMode::kStrict, GetSiteMode(prefs_, page));

  SetSiteMode(prefs_, page, ShieldsMode::kStandard);
  EXPECT_TRUE(prefs_.GetDict(eg::pref_names::kShieldsSites).empty());
}

TEST_F(EgShieldsUiSiteModeTest, UnknownModeReadsAsStandard) {
  base::DictValue site;
  site.Set(kSiteModeKey, "loud");
  base::DictValue sites;
  sites.Set("https://shop.test", std::move(site));
  prefs_.SetDict(eg::pref_names::kShieldsSites, std::move(sites));
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteMode(prefs_, GURL("https://shop.test/")));
}

TEST_F(EgShieldsUiSiteModeTest, ModeStringsRoundTrip) {
  for (ShieldsMode mode :
       {ShieldsMode::kStandard, ShieldsMode::kStrict, ShieldsMode::kOff}) {
    EXPECT_EQ(mode, ModeFromString(ModeToString(mode)));
  }
  EXPECT_FALSE(ModeFromString("").has_value());
}

}  // namespace eg::shields_ui
