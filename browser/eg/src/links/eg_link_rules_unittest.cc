// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/links/eg_link_rules.h"

#include <string>
#include <utility>
#include <vector>

#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::links {

namespace {

base::Value::Dict Rule(const std::string& pattern,
                       const std::string& profile_id,
                       bool enabled = true) {
  base::Value::Dict dict;
  dict.Set(kRuleIdKey, "rule-" + pattern);
  dict.Set(kRulePatternKey, pattern);
  dict.Set(kRuleProfileIdKey, profile_id);
  dict.Set(kRuleEnabledKey, enabled);
  return dict;
}

}  // namespace

TEST(EgLinkRulesTest, NormalizePattern) {
  EXPECT_EQ("mail.google.com", NormalizePattern(" Mail.Google.COM. "));
  EXPECT_EQ("*.electroglobal.in", NormalizePattern("*.ElectroGlobal.in"));
  EXPECT_EQ("", NormalizePattern(""));
  EXPECT_EQ("", NormalizePattern("*"));
  EXPECT_EQ("", NormalizePattern("*."));
  EXPECT_EQ("", NormalizePattern("https://mail.google.com"));
  EXPECT_EQ("", NormalizePattern("mail.google.com/inbox"));
  EXPECT_EQ("", NormalizePattern("mail.google.com:443"));
  EXPECT_EQ("", NormalizePattern("mail.*.com"));
  EXPECT_EQ("", NormalizePattern("a..b"));
}

TEST(EgLinkRulesTest, ParseSkipsBadEntries) {
  base::Value::List list;
  list.Append(Rule("mail.google.com", "p1"));
  list.Append("not a dict");
  list.Append(Rule("https://bad", "p2"));
  list.Append(Rule("ok.example", ""));
  base::Value::Dict no_enabled;
  no_enabled.Set(kRulePatternKey, "*.example.org");
  no_enabled.Set(kRuleProfileIdKey, "p3");
  list.Append(std::move(no_enabled));

  std::vector<LinkRule> rules = ParseLinkRules(list);
  ASSERT_EQ(2u, rules.size());
  EXPECT_EQ("mail.google.com", rules[0].pattern);
  EXPECT_EQ("p1", rules[0].eg_profile_id);
  EXPECT_EQ("*.example.org", rules[1].pattern);
  EXPECT_TRUE(rules[1].enabled);
}

TEST(EgLinkRulesTest, ParseCapsAt200) {
  base::Value::List list;
  for (int i = 0; i < 250; ++i) {
    list.Append(Rule("h" + std::to_string(i) + ".example", "p"));
  }
  EXPECT_EQ(kMaxLinkRules, ParseLinkRules(list).size());
}

TEST(EgLinkRulesTest, MatchScore) {
  EXPECT_GT(MatchScore("*.electroglobal.in", "a.electroglobal.in"), 0);
  EXPECT_GT(MatchScore("*.electroglobal.in", "a.b.electroglobal.in"), 0);
  EXPECT_GT(MatchScore("*.electroglobal.in", "electroglobal.in"), 0);
  EXPECT_EQ(0, MatchScore("*.electroglobal.in", "notelectroglobal.in"));
  EXPECT_EQ(0, MatchScore("*.electroglobal.in", "electroglobal.in.evil.com"));
  EXPECT_GT(MatchScore("mail.google.com", "mail.google.com"), 0);
  EXPECT_EQ(0, MatchScore("mail.google.com", "x.mail.google.com"));
  EXPECT_GT(MatchScore("mail.google.com", "mail.google.com"),
            MatchScore("*.mail.google.com", "mail.google.com"));
  EXPECT_GT(MatchScore("*.mail.google.com", "a.mail.google.com"),
            MatchScore("*.google.com", "a.mail.google.com"));
}

TEST(EgLinkRulesTest, MostSpecificWins) {
  base::Value::List list;
  list.Append(Rule("*.google.com", "personal"));
  list.Append(Rule("mail.google.com", "office"));
  list.Append(Rule("*.electroglobal.in", "office"));
  std::vector<LinkRule> rules = ParseLinkRules(list);

  EXPECT_EQ("office", FindProfileIdForUrl(
                          rules, GURL("https://mail.google.com/mail/u/0")));
  EXPECT_EQ("personal",
            FindProfileIdForUrl(rules, GURL("https://docs.google.com/")));
  EXPECT_EQ("office", FindProfileIdForUrl(
                          rules, GURL("https://crm.electroglobal.in/x?y=1")));
  EXPECT_EQ("office",
            FindProfileIdForUrl(rules, GURL("http://ELECTROGLOBAL.in./")));
  EXPECT_EQ("", FindProfileIdForUrl(rules, GURL("https://example.com/")));
}

TEST(EgLinkRulesTest, DisabledAndNonWebIgnored) {
  base::Value::List list;
  list.Append(Rule("mail.google.com", "office", /*enabled=*/false));
  list.Append(Rule("*.example.com", "p"));
  std::vector<LinkRule> rules = ParseLinkRules(list);

  EXPECT_EQ("", FindProfileIdForUrl(rules, GURL("https://mail.google.com/")));
  EXPECT_EQ("", FindProfileIdForUrl(rules, GURL("ftp://a.example.com/")));
  EXPECT_EQ("", FindProfileIdForUrl(rules, GURL("file:///C:/a.html")));
  EXPECT_EQ("", FindProfileIdForUrl(rules, GURL("not a url")));
}

TEST(EgLinkRulesTest, TieGoesToFirstRule) {
  base::Value::List list;
  list.Append(Rule("*.example.com", "first"));
  list.Append(Rule("*.example.com", "second"));
  EXPECT_EQ("first", FindProfileIdForUrl(ParseLinkRules(list),
                                         GURL("https://a.example.com/")));
}

}  // namespace eg::links
