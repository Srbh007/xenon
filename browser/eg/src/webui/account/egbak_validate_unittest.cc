// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the restore checks and merges (P4-15): profile meta fields, link
// rules, the Hello lock that a restore never turns off.

#include "chrome/browser/eg/webui/account/egbak_validate.h"

#include <string>

#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::backup {
namespace {

constexpr char kIdA[] = "0f8fad5b-d9cb-469f-a165-70867728950e";
constexpr char kIdB[] = "7c9e6679-7425-40de-944b-e07fc1f90ae7";
constexpr char kRule1[] = "16fd2706-8baf-433b-82eb-8c7fada847da";
constexpr char kRule2[] = "886313e1-3b8a-4372-9b90-0c9aee199e5d";

base::Value Parse(const char* json) {
  return base::JSONReader::Read(json, base::JSON_PARSE_RFC).value();
}

TEST(EgbakValidateTest, ProfileMetaKeepsOnlyGoodFields) {
  std::string json = std::string(R"({")") + kIdA +
                     R"(":{"color":"#12ab9F","group":"Work","icon":39,
      "lock_with_hello":true,"open_at_startup":"yes","extra":1,
      "default_search":"<script>"},"not-a-uuid":{"color":"#000000"}})";
  std::optional<base::Value> clean =
      CleanLocalStatePref("eg.profiles", Parse(json.c_str()));
  ASSERT_TRUE(clean && clean->is_dict());
  ASSERT_EQ(clean->GetDict().size(), 1u);
  const base::DictValue* meta = clean->GetDict().FindDict(kIdA);
  ASSERT_TRUE(meta);
  EXPECT_EQ(*meta->FindString("color"), "#12ab9F");
  EXPECT_EQ(*meta->FindString("group"), "Work");
  EXPECT_EQ(meta->FindInt("icon"), 39);
  EXPECT_EQ(meta->FindBool("lock_with_hello"), true);
  EXPECT_FALSE(meta->Find("open_at_startup"));
  EXPECT_FALSE(meta->Find("extra"));
  EXPECT_FALSE(meta->Find("default_search"));
}

TEST(EgbakValidateTest, RestoreNeverTurnsTheLockOff) {
  base::DictValue local;
  local.Set(kIdA, base::DictValue().Set("lock_with_hello", true));
  local.Set(kIdB, base::DictValue().Set("lock_with_hello", false));
  base::DictValue restored;
  restored.Set(kIdA, base::DictValue()
                         .Set("lock_with_hello", false)
                         .Set("color", "#000000"));
  restored.Set(kIdB, base::DictValue().Set("lock_with_hello", true));
  base::DictValue merged = MergeProfileMeta(local, restored);
  EXPECT_EQ(merged.FindDict(kIdA)->FindBool("lock_with_hello"), true);
  EXPECT_EQ(*merged.FindDict(kIdA)->FindString("color"), "#000000");
  EXPECT_EQ(merged.FindDict(kIdB)->FindBool("lock_with_hello"), true);
}

TEST(EgbakValidateTest, LinkRulesAreCheckedAndMergedById) {
  std::string json = std::string(R"([{"id":")") + kRule1 +
                     R"(","pattern":"*.mail.xenon.test","eg_profile_id":")" +
                     kIdA + R"(","enabled":false},{"id":")" + kRule2 +
                     R"(","pattern":"Bad Pattern!","eg_profile_id":")" + kIdA +
                     R"("},{"id":"x","pattern":"a.test","eg_profile_id":")" +
                     kIdA + R"("}])";
  std::optional<base::Value> clean =
      CleanLocalStatePref("eg.link_rules", Parse(json.c_str()));
  ASSERT_TRUE(clean && clean->is_list());
  ASSERT_EQ(clean->GetList().size(), 1u);
  EXPECT_EQ(clean->GetList()[0].GetDict().FindBool("enabled"), false);

  base::ListValue local;
  local.Append(base::DictValue()
                   .Set("id", kRule1)
                   .Set("pattern", "old.xenon.test")
                   .Set("eg_profile_id", kIdB));
  local.Append(base::DictValue()
                   .Set("id", kRule2)
                   .Set("pattern", "mine.xenon.test")
                   .Set("eg_profile_id", kIdB));
  base::ListValue merged = MergeLinkRules(local, clean->GetList());
  ASSERT_EQ(merged.size(), 2u);
  EXPECT_EQ(*merged[0].GetDict().FindString("pattern"), "*.mail.xenon.test");
  EXPECT_EQ(*merged[1].GetDict().FindString("pattern"), "mine.xenon.test");
}

TEST(EgbakValidateTest, ScalarPrefsAreRangeChecked) {
  EXPECT_TRUE(CleanLocalStatePref("eg.theme.font_scale", base::Value(110)));
  EXPECT_FALSE(CleanLocalStatePref("eg.theme.font_scale", base::Value(10)));
  EXPECT_FALSE(CleanLocalStatePref("eg.memory.budget_mb", base::Value(0)));
  EXPECT_FALSE(CleanLocalStatePref("eg.sync.state", base::Value("x")));
  EXPECT_TRUE(CleanProfilePref("eg.theme.accent", base::Value("#0E7C66")));
  EXPECT_FALSE(CleanProfilePref("eg.theme.accent", base::Value("#0E7C6")));
  std::optional<base::Value> sites = CleanProfilePref(
      "eg.shields.sites",
      Parse(R"({"https://a.xenon.test":{"mode":"strict"},
                "https://b.xenon.test/path":{"mode":"off"},
                "https://c.xenon.test":{"mode":"loud"}})"));
  ASSERT_TRUE(sites && sites->is_dict());
  EXPECT_EQ(sites->GetDict().size(), 1u);
  std::optional<base::Value> types = CleanProfilePref(
      "eg.sync.enabled_types",
      Parse(R"(["passwords","passwords","history"])"));
  ASSERT_TRUE(types && types->is_list());
  EXPECT_EQ(types->GetList().size(), 1u);
}

TEST(EgbakValidateTest, ShieldsMergeKeepsTheStricterMode) {
  base::DictValue local;
  local.Set("https://a.xenon.test", base::DictValue().Set("mode", "strict"));
  local.Set("https://b.xenon.test", base::DictValue().Set("mode", "off"));
  base::DictValue restored;
  restored.Set("https://a.xenon.test", base::DictValue().Set("mode", "off"));
  restored.Set("https://b.xenon.test",
               base::DictValue().Set("mode", "standard"));
  restored.Set("https://c.xenon.test", base::DictValue().Set("mode", "off"));
  restored.Set("https://d.xenon.test",
               base::DictValue().Set("mode", "strict"));
  base::DictValue merged = MergeShieldsSites(local, restored);
  EXPECT_EQ(merged.size(), 3u);
  EXPECT_EQ(*merged.FindDict("https://a.xenon.test")->FindString("mode"),
            "strict");
  EXPECT_EQ(*merged.FindDict("https://b.xenon.test")->FindString("mode"),
            "standard");
  EXPECT_FALSE(merged.Find("https://c.xenon.test"));
  EXPECT_TRUE(merged.Find("https://d.xenon.test"));
}

TEST(EgbakValidateTest, ShieldsMergeIsCapped) {
  base::DictValue local;
  for (int i = 0; i < 5000; ++i) {
    local.Set("https://s" + base::NumberToString(i) + ".xenon.test",
              base::DictValue().Set("mode", "standard"));
  }
  base::DictValue restored;
  restored.Set("https://new.xenon.test",
               base::DictValue().Set("mode", "strict"));
  EXPECT_EQ(MergeShieldsSites(local, restored).size(), 5000u);
}

TEST(EgbakValidateTest, ProfileNameIsCapped) {
  EXPECT_EQ(CapProfileName(std::u16string(150, u'a')).size(),
            kMaxProfileNameChars);
  std::u16string name(kMaxProfileNameChars - 1, u'a');
  name += u"\U0001F600";
  EXPECT_EQ(CapProfileName(name).size(), kMaxProfileNameChars - 1);
}

}  // namespace
}  // namespace eg::backup
