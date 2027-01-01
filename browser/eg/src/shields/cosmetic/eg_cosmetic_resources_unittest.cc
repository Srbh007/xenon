// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the cosmetic filter logic (P3-08): the engine's JSON, the
// stylesheet and the per-site Shields mode.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::shields {

TEST(EgCosmeticResourcesTest, ParsesEngineJson) {
  const std::optional<EgCosmeticResources> resources = ParseCosmeticResources(
      R"({"hide_selectors":[".ad-banner","#ad-top"],)"
      R"("procedural_actions":[)"
      R"("{\"selector\":[{\"type\":\"css-selector\",\"arg\":\".promo\"}],)"
      R"(\"action\":{\"type\":\"style\",\"arg\":\"opacity: 0\"}}",)"
      R"("{\"selector\":[{\"type\":\"css-selector\",\"arg\":\".gone\"}],)"
      R"(\"action\":{\"type\":\"remove\"}}",)"
      R"("{\"selector\":[{\"type\":\"css-selector\",\"arg\":\"div\"},)"
      R"({\"type\":\"has-text\",\"arg\":\"Sponsored\"}]}"],)"
      R"("exceptions":[".keep"],"injected_script":"window.x=1;",)"
      R"("generichide":true})");
  ASSERT_TRUE(resources);
  EXPECT_EQ((std::vector<std::string>{".ad-banner", "#ad-top"}),
            resources->hide_selectors);
  // The has-text filter needs script and is skipped.
  EXPECT_EQ((std::vector<std::string>{".promo{opacity: 0}",
                                      ".gone{display:none !important}"}),
            resources->style_rules);
  EXPECT_EQ((std::vector<std::string>{".keep"}), resources->exceptions);
  EXPECT_EQ("window.x=1;", resources->injected_script);
  EXPECT_TRUE(resources->generichide);
}

TEST(EgCosmeticResourcesTest, RejectsEmptyAndBadJson) {
  EXPECT_FALSE(ParseCosmeticResources(""));
  EXPECT_FALSE(ParseCosmeticResources("not json"));
  EXPECT_FALSE(ParseCosmeticResources("[1,2]"));
  const std::optional<EgCosmeticResources> empty =
      ParseCosmeticResources("{}");
  ASSERT_TRUE(empty);
  EXPECT_TRUE(empty->hide_selectors.empty());
  EXPECT_FALSE(empty->generichide);
}

TEST(EgCosmeticResourcesTest, StylesheetHasOneRulePerSafeSelector) {
  EXPECT_EQ("", BuildHideStylesheet({}, {}));
  EXPECT_EQ(
      ".a{display:none !important}\n#b{display:none !important}\n"
      ".c{color: red}\n",
      BuildHideStylesheet({".a", "#b", "x{}y", "z;", ""}, {".c{color: red}"}));
}

TEST(EgCosmeticResourcesTest, StyleWithBracesIsDropped) {
  const std::optional<EgCosmeticResources> resources = ParseCosmeticResources(
      R"({"procedural_actions":[)"
      R"("{\"selector\":[{\"type\":\"css-selector\",\"arg\":\".x\"}],)"
      R"(\"action\":{\"type\":\"style\",\"arg\":\"} body{display:none\"}}"]})");
  ASSERT_TRUE(resources);
  EXPECT_TRUE(resources->style_rules.empty());
}

TEST(EgCosmeticResourcesTest, SiteModeOffStopsFiltering) {
  base::DictValue sites;
  base::DictValue off;
  off.Set("mode", "off");
  sites.Set("https://news.site.test", std::move(off));
  base::DictValue strict;
  strict.Set("mode", "strict");
  sites.Set("https://shop.site.test", std::move(strict));

  EXPECT_FALSE(
      ShouldFilterSite(true, sites, GURL("https://news.site.test/a?b")));
  EXPECT_TRUE(ShouldFilterSite(true, sites, GURL("https://shop.site.test/")));
  EXPECT_TRUE(ShouldFilterSite(true, sites, GURL("https://other.site.test/")));
  EXPECT_FALSE(
      ShouldFilterSite(false, sites, GURL("https://other.site.test/")));
  EXPECT_FALSE(ShouldFilterSite(true, sites, GURL("chrome://settings")));
  EXPECT_FALSE(ShouldFilterSite(true, sites, GURL()));
}

}  // namespace eg::shields
