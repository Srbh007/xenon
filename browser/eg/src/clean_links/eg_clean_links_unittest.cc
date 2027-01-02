// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for clean links (P5-02): which parameters go, which stay, and that
// the pref switches it off.

#include "chrome/browser/eg/clean_links/eg_clean_links.h"

#include <string>

#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::clean_links {

namespace {

std::string Strip(const std::string& spec) {
  return StripTrackingParams(GURL(spec)).spec();
}

}  // namespace

TEST(EgCleanLinksTest, KnowsTrackingParams) {
  EXPECT_TRUE(IsTrackingParam("utm_source"));
  EXPECT_TRUE(IsTrackingParam("UTM_Campaign"));
  EXPECT_TRUE(IsTrackingParam("fbclid"));
  EXPECT_TRUE(IsTrackingParam("gclid"));
  EXPECT_FALSE(IsTrackingParam("id"));
  EXPECT_FALSE(IsTrackingParam("utm"));
  EXPECT_FALSE(IsTrackingParam(""));
}

TEST(EgCleanLinksTest, RemovesOnlyTrackingParams) {
  EXPECT_EQ("https://shop.test/p?id=7&color=red",
            Strip("https://shop.test/p?utm_source=wa&id=7&fbclid=x&color=red"));
  EXPECT_EQ("https://shop.test/p#top",
            Strip("https://shop.test/p?gclid=1&utm_medium=cpc#top"));
  // Why: kept parameters keep their exact bytes and order.
  EXPECT_EQ("https://shop.test/s?q=a%20b&flag",
            Strip("https://shop.test/s?q=a%20b&utm_term=z&flag"));
}

TEST(EgCleanLinksTest, LeavesCleanAndNonHttpUrlsAlone) {
  EXPECT_EQ("https://shop.test/p?id=7", Strip("https://shop.test/p?id=7"));
  EXPECT_EQ("https://shop.test/", Strip("https://shop.test/"));
  EXPECT_EQ("ftp://files.test/a?utm_source=x",
            Strip("ftp://files.test/a?utm_source=x"));
}

TEST(EgCleanLinksTest, PrefTurnsItOff) {
  TestingPrefServiceSimple prefs;
  prefs.registry()->RegisterBooleanPref(eg::pref_names::kShieldsCleanLinks,
                                        true);
  const GURL dirty("https://shop.test/p?utm_source=wa&id=7");
  EXPECT_EQ(GURL("https://shop.test/p?id=7"), CleanUrlForCopy(&prefs, dirty));
  prefs.SetBoolean(eg::pref_names::kShieldsCleanLinks, false);
  EXPECT_EQ(dirty, CleanUrlForCopy(&prefs, dirty));
  EXPECT_EQ(dirty, CleanUrlForCopy(nullptr, dirty));
}

TEST(EgCleanLinksTest, OmniboxCopyRewritesOnlyWholeUrls) {
  TestingPrefServiceSimple prefs;
  prefs.registry()->RegisterBooleanPref(eg::pref_names::kShieldsCleanLinks,
                                        true);
  GURL url("https://shop.test/p?fbclid=1&id=7");
  std::u16string text = u"https://shop.test/p?fbclid=1&id=7";
  CleanOmniboxCopy(&prefs, &url, &text);
  EXPECT_EQ(u"https://shop.test/p?id=7", text);
  EXPECT_EQ(GURL("https://shop.test/p?id=7"), url);

  // A partial selection is not a URL and stays exactly as selected.
  GURL guess("https://shop.test/p?fbclid=1");
  std::u16string partial = u"p?fbclid=1";
  CleanOmniboxCopy(&prefs, &guess, &partial);
  EXPECT_EQ(u"p?fbclid=1", partial);
}

}  // namespace eg::clean_links
