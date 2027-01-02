// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for EgAdblockEngine (P3-10): network matching, the cached .dat
// round trip, cosmetic resources and generic selectors (P3-08), run against
// small fixture lists in test/data (an EasyList sample and the rule shapes
// uBO uses on YouTube). Nothing is downloaded.

#include "chrome/browser/eg/shields/eg_adblock_engine.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/base_paths.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/path_service.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

std::string ReadFixture(const char* name) {
  base::FilePath root;
  EXPECT_TRUE(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
  std::string text;
  EXPECT_TRUE(base::ReadFileToString(
      root.AppendASCII("chrome/browser/eg/shields/test/data").AppendASCII(name),
      &text))
      << name;
  return text;
}

bool Blocked(EgAdblockEngine& engine,
             const char* url,
             const char* source,
             const char* type) {
  return engine.Matches(GURL(url), GURL(source), type).matched;
}

// Why a helper: the engine returns JSON sets, whose order is not fixed.
bool ListHas(const base::DictValue& dict,
             const char* key,
             const std::string& item) {
  const base::ListValue* list = dict.FindList(key);
  if (!list) {
    return false;
  }
  for (const base::Value& value : *list) {
    if (value.is_string() && value.GetString() == item) {
      return true;
    }
  }
  return false;
}

base::DictValue CosmeticFor(EgAdblockEngine& engine, const char* url) {
  std::optional<base::DictValue> dict = base::JSONReader::ReadDict(
      engine.UrlCosmeticResources(GURL(url)), base::JSON_PARSE_RFC);
  EXPECT_TRUE(dict) << url;
  return dict ? std::move(*dict) : base::DictValue();
}

bool Contains(const std::vector<std::string>& list, const std::string& item) {
  for (const std::string& entry : list) {
    if (entry == item) {
      return true;
    }
  }
  return false;
}

}  // namespace

TEST(EgAdblockEngineTest, EmptyEngineMatchesNothing) {
  EgAdblockEngine engine;
  EXPECT_FALSE(engine.has_rules());
  EXPECT_FALSE(Blocked(engine, "https://ads.adnet.test/a.js",
                       "https://news.site.test/", "script"));
  EXPECT_EQ("", engine.UrlCosmeticResources(GURL("https://news.site.test/")));
  EXPECT_TRUE(engine.HiddenClassIdSelectors({"ad-banner"}, {}, {}).empty());
}

TEST(EgAdblockEngineTest, EasyListNetworkRules) {
  EgAdblockEngine engine;
  ASSERT_TRUE(engine.LoadLists({ReadFixture("easylist-sample.txt")}));
  ASSERT_TRUE(engine.has_rules());

  EXPECT_TRUE(Blocked(engine, "https://ads.adnet.test/banner.js",
                      "https://news.site.test/", "script"));
  // @@ exception.
  EXPECT_FALSE(Blocked(engine, "https://ads.adnet.test/allowed.js",
                       "https://news.site.test/", "script"));
  // $third-party: blocked from another site, allowed on its own.
  EXPECT_TRUE(Blocked(engine, "https://track.adnet.test/p.gif",
                      "https://news.site.test/", "image"));
  EXPECT_FALSE(Blocked(engine, "https://track.adnet.test/p.gif",
                       "https://track.adnet.test/", "image"));
  EXPECT_FALSE(Blocked(engine, "https://cdn.site.test/app.js",
                       "https://news.site.test/", "script"));
  // Only http(s) is checked.
  EXPECT_FALSE(Blocked(engine, "ftp://ads.adnet.test/a.js",
                       "https://news.site.test/", "other"));
}

TEST(EgAdblockEngineTest, SerializedEngineKeepsRules) {
  EgAdblockEngine engine;
  ASSERT_TRUE(engine.LoadLists({ReadFixture("easylist-sample.txt")}));
  const std::vector<uint8_t> data = engine.Serialize();
  ASSERT_FALSE(data.empty());

  EgAdblockEngine cached;
  ASSERT_TRUE(cached.LoadSerialized(data));
  EXPECT_TRUE(Blocked(cached, "https://ads.adnet.test/banner.js",
                      "https://news.site.test/", "script"));
  // Bad data keeps the current rules.
  const std::vector<uint8_t> junk = {1, 2, 3};
  EXPECT_FALSE(cached.LoadSerialized(junk));
  EXPECT_TRUE(cached.has_rules());
}

TEST(EgAdblockEngineTest, GenericClassAndIdSelectors) {
  EgAdblockEngine engine;
  ASSERT_TRUE(engine.LoadLists({ReadFixture("easylist-sample.txt")}));

  const std::vector<std::string> selectors = engine.HiddenClassIdSelectors(
      {"ad-banner", "content"}, {"ad-top", "main"}, {});
  EXPECT_TRUE(Contains(selectors, ".ad-banner"));
  EXPECT_TRUE(Contains(selectors, "#ad-top"));
  EXPECT_FALSE(Contains(selectors, ".content"));
  EXPECT_FALSE(Contains(selectors, "#main"));

  // A page's #@# exception removes the generic rule.
  const std::vector<std::string> excepted = engine.HiddenClassIdSelectors(
      {"ad-banner"}, {}, {".ad-banner"});
  EXPECT_FALSE(Contains(excepted, ".ad-banner"));
}

TEST(EgAdblockEngineTest, SiteCosmeticRulesAndExceptions) {
  EgAdblockEngine engine;
  ASSERT_TRUE(engine.LoadLists({ReadFixture("easylist-sample.txt")}));

  const base::DictValue news = CosmeticFor(engine, "https://news.site.test/");
  EXPECT_TRUE(ListHas(news, "hide_selectors", ".sponsored-box"));
  EXPECT_TRUE(ListHas(news, "exceptions", ".ad-banner"));
  EXPECT_FALSE(news.FindBool("generichide").value_or(true));

  const base::DictValue other =
      CosmeticFor(engine, "https://other.site.test/");
  EXPECT_FALSE(ListHas(other, "hide_selectors", ".sponsored-box"));
  EXPECT_FALSE(ListHas(other, "exceptions", ".ad-banner"));
}

TEST(EgAdblockEngineTest, YouTubeScriptletAndRules) {
  EgAdblockEngine engine;
  engine.UseResources(ReadFixture("resources-sample.json"));
  ASSERT_TRUE(engine.LoadLists({ReadFixture("youtube-sample.txt")}));

  const base::DictValue watch =
      CosmeticFor(engine, "https://www.youtube.com/watch?v=fixture");
  const std::string* script = watch.FindString("injected_script");
  ASSERT_TRUE(script);
  EXPECT_NE(std::string::npos, script->find("egSetConstant"));
  EXPECT_NE(std::string::npos,
            script->find("ytInitialPlayerResponse.playerAds"));
  EXPECT_TRUE(ListHas(watch, "hide_selectors", "ytd-ad-slot-renderer"));

  EXPECT_TRUE(Blocked(engine, "https://www.youtube.com/api/stats/ads?ver=2",
                      "https://www.youtube.com/watch?v=fixture",
                      "xmlhttprequest"));

  // Other sites get no YouTube scriptlet.
  const base::DictValue other =
      CosmeticFor(engine, "https://news.site.test/");
  const std::string* other_script = other.FindString("injected_script");
  EXPECT_TRUE(!other_script || other_script->empty());
}

TEST(EgAdblockEngineTest, ResourcesSurviveListReload) {
  EgAdblockEngine engine;
  engine.UseResources(ReadFixture("resources-sample.json"));
  ASSERT_TRUE(engine.LoadLists({ReadFixture("easylist-sample.txt")}));
  // A later list update keeps the scriptlet resources (UseResources() doc).
  ASSERT_TRUE(engine.LoadLists({ReadFixture("youtube-sample.txt")}));
  const base::DictValue watch =
      CosmeticFor(engine, "https://www.youtube.com/watch?v=fixture");
  const std::string* script = watch.FindString("injected_script");
  ASSERT_TRUE(script);
  EXPECT_NE(std::string::npos, script->find("egSetConstant"));
}

}  // namespace eg::shields
