// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the per-site Shields mode (P3-07): parsing, the site key, the
// master switch and how eg.shields.sites is written.

#include "chrome/browser/eg/shields/net/eg_shields_site_mode.h"

#include <optional>
#include <utility>

#include "base/json/values_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::shields {

namespace {

namespace pn = ::eg::pref_names;

url::Origin Site(const char* spec) {
  return url::Origin::Create(GURL(spec));
}

class EgShieldsSiteModeTest : public testing::Test {
 protected:
  EgShieldsSiteModeTest() {
    // Why register here: the profile registration lives in eg_prefs.cc with
    // other profile prefs; these two are all this code reads.
    prefs_.registry()->RegisterBooleanPref(pn::kShieldsEnabled, true);
    prefs_.registry()->RegisterDictionaryPref(pn::kShieldsSites);
  }

  TestingPrefServiceSimple prefs_;
};

}  // namespace

TEST(EgShieldsModeStringTest, RoundTripsAndAliases) {
  for (ShieldsMode mode :
       {ShieldsMode::kOff, ShieldsMode::kStandard, ShieldsMode::kStrict}) {
    EXPECT_EQ(mode, ShieldsModeFromString(ShieldsModeToString(mode)));
  }
  EXPECT_EQ(ShieldsMode::kStrict, ShieldsModeFromString("aggressive"));
  EXPECT_EQ(std::nullopt, ShieldsModeFromString("Strict"));
  EXPECT_EQ(std::nullopt, ShieldsModeFromString(""));
}

TEST(EgShieldsSiteKeyTest, OriginOnlyForHttp) {
  EXPECT_EQ("https://news.site.in",
            ShieldsSiteKey(Site("https://news.site.in/a?b")));
  EXPECT_EQ("http://site.in:8080",
            ShieldsSiteKey(Site("http://site.in:8080/")));
  EXPECT_EQ("", ShieldsSiteKey(Site("chrome://settings")));
  EXPECT_EQ("", ShieldsSiteKey(url::Origin()));
  // A sandboxed frame follows the site that made it.
  const url::Origin sandboxed =
      Site("https://site.in/").DeriveNewOpaqueOrigin();
  EXPECT_EQ("https://site.in", ShieldsSiteKey(sandboxed));
}

TEST_F(EgShieldsSiteModeTest, DefaultsToStandard) {
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteShieldsMode(prefs_, Site("https://site.in")));
  EXPECT_EQ(ShieldsMode::kStandard,
            GetEffectiveShieldsMode(prefs_, Site("https://site.in")));
}

TEST_F(EgShieldsSiteModeTest, SetAndReadBack) {
  const url::Origin site = Site("https://site.in/page");
  EXPECT_TRUE(SetSiteShieldsMode(prefs_, site, ShieldsMode::kOff));
  EXPECT_EQ(ShieldsMode::kOff, GetSiteShieldsMode(prefs_, site));
  EXPECT_EQ(ShieldsMode::kOff, GetEffectiveShieldsMode(prefs_, site));

  const base::DictValue* entry =
      prefs_.GetDict(pn::kShieldsSites).FindDict("https://site.in");
  ASSERT_TRUE(entry);
  EXPECT_EQ("off", *entry->FindString(kShieldsSiteModeKey));
  EXPECT_TRUE(entry->Find(kShieldsSiteUpdatedAtKey));

  EXPECT_TRUE(SetSiteShieldsMode(prefs_, site, ShieldsMode::kStrict));
  EXPECT_EQ(ShieldsMode::kStrict, GetSiteShieldsMode(prefs_, site));
  // Other sites keep the default.
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteShieldsMode(prefs_, Site("https://other.in")));
}

TEST_F(EgShieldsSiteModeTest, StandardRemovesTheEntry) {
  const url::Origin site = Site("https://site.in");
  SetSiteShieldsMode(prefs_, site, ShieldsMode::kStrict);
  EXPECT_TRUE(SetSiteShieldsMode(prefs_, site, ShieldsMode::kStandard));
  EXPECT_TRUE(prefs_.GetDict(pn::kShieldsSites).empty());
}

TEST_F(EgShieldsSiteModeTest, NonHttpSiteIsNeverStoredAndIsOff) {
  const url::Origin site = Site("chrome://newtab");
  EXPECT_FALSE(SetSiteShieldsMode(prefs_, site, ShieldsMode::kStrict));
  EXPECT_TRUE(prefs_.GetDict(pn::kShieldsSites).empty());
  EXPECT_EQ(ShieldsMode::kOff, GetEffectiveShieldsMode(prefs_, site));
}

TEST_F(EgShieldsSiteModeTest, MasterSwitchTurnsEverySiteOff) {
  const url::Origin site = Site("https://site.in");
  SetSiteShieldsMode(prefs_, site, ShieldsMode::kStrict);
  prefs_.SetBoolean(pn::kShieldsEnabled, false);
  EXPECT_EQ(ShieldsMode::kOff, GetEffectiveShieldsMode(prefs_, site));
  // The button still shows the site's own choice.
  EXPECT_EQ(ShieldsMode::kStrict, GetSiteShieldsMode(prefs_, site));
}

TEST_F(EgShieldsSiteModeTest, BadEntriesReadAsStandard) {
  base::DictValue sites;
  sites.Set("https://a.in", "strict");  // not a dict
  base::DictValue bad_mode;
  bad_mode.Set(kShieldsSiteModeKey, "loud");
  sites.Set("https://b.in", std::move(bad_mode));
  prefs_.SetDict(pn::kShieldsSites, std::move(sites));
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteShieldsMode(prefs_, Site("https://a.in")));
  EXPECT_EQ(ShieldsMode::kStandard,
            GetSiteShieldsMode(prefs_, Site("https://b.in")));
}

TEST_F(EgShieldsSiteModeTest, CapDropsTheOldestSite) {
  base::DictValue sites;
  for (size_t i = 0; i < kMaxShieldsSites; ++i) {
    base::DictValue entry;
    entry.Set(kShieldsSiteModeKey, "off");
    entry.Set(kShieldsSiteUpdatedAtKey,
              base::TimeToValue(base::Time::FromSecondsSinceUnixEpoch(
                  1000000 + static_cast<double>(i))));
    sites.Set("https://s" + base::NumberToString(i) + ".in", std::move(entry));
  }
  prefs_.SetDict(pn::kShieldsSites, std::move(sites));

  EXPECT_TRUE(SetSiteShieldsMode(prefs_, Site("https://new.in"),
                                 ShieldsMode::kStrict));
  const base::DictValue& stored = prefs_.GetDict(pn::kShieldsSites);
  EXPECT_EQ(kMaxShieldsSites, stored.size());
  EXPECT_FALSE(stored.contains("https://s0.in"));
  EXPECT_TRUE(stored.contains("https://s1.in"));
  EXPECT_TRUE(stored.contains("https://new.in"));

  // Changing a site already stored drops nothing.
  EXPECT_TRUE(SetSiteShieldsMode(prefs_, Site("https://s1.in"),
                                 ShieldsMode::kStrict));
  EXPECT_EQ(kMaxShieldsSites, prefs_.GetDict(pn::kShieldsSites).size());
  EXPECT_TRUE(prefs_.GetDict(pn::kShieldsSites).contains("https://s2.in"));
}

}  // namespace eg::shields
