// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the chrome://eg-newtab shortcuts store (pure, no browser).

#include "chrome/browser/eg/webui/newtab/eg_ntp_shortcuts.h"

#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::webui {
namespace {

std::vector<std::string> Urls(const base::ListValue& list) {
  std::vector<std::string> urls;
  for (const NtpShortcut& shortcut : ReadShortcuts(list)) {
    urls.push_back(shortcut.url);
  }
  return urls;
}

// Why a helper: most tests start from a list of N distinct shortcuts.
base::ListValue ListOf(int count) {
  base::ListValue list;
  for (int i = 0; i < count; ++i) {
    EXPECT_TRUE(AddShortcut(list, "Site " + base::NumberToString(i),
                            "https://site" + base::NumberToString(i) +
                                ".example/"));
  }
  return list;
}

TEST(EgNtpShortcutsTest, AddStoresCanonicalUrlAndTitle) {
  base::ListValue list;
  EXPECT_TRUE(AddShortcut(list, "  Mail  ", "https://MAIL.Example.com"));
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  ASSERT_EQ(shortcuts.size(), 1u);
  EXPECT_EQ(shortcuts[0].title, "Mail");
  EXPECT_EQ(shortcuts[0].url, "https://mail.example.com/");
  ASSERT_EQ(list.size(), 1u);
  const base::DictValue* dict = list.front().GetIfDict();
  ASSERT_TRUE(dict);
  EXPECT_EQ(*dict->FindString(kNtpShortcutTitleKey), "Mail");
  EXPECT_EQ(*dict->FindString(kNtpShortcutUrlKey), "https://mail.example.com/");
}

TEST(EgNtpShortcutsTest, AddAcceptsHttp) {
  base::ListValue list;
  EXPECT_TRUE(AddShortcut(list, "Router", "http://192.168.1.1/"));
  EXPECT_EQ(Urls(list), std::vector<std::string>({"http://192.168.1.1/"}));
}

TEST(EgNtpShortcutsTest, AddRefusesJavascriptUrl) {
  base::ListValue list;
  EXPECT_FALSE(AddShortcut(list, "x", "javascript:alert(1)"));
  EXPECT_TRUE(list.empty());
}

TEST(EgNtpShortcutsTest, AddRefusesOtherSchemesAndInvalidUrls) {
  base::ListValue list;
  EXPECT_FALSE(AddShortcut(list, "x", "chrome://settings"));
  EXPECT_FALSE(AddShortcut(list, "x", "file:///C:/Windows"));
  EXPECT_FALSE(AddShortcut(list, "x", "data:text/html,hi"));
  EXPECT_FALSE(AddShortcut(list, "x", "not a url"));
  EXPECT_FALSE(AddShortcut(list, "x", ""));
  EXPECT_FALSE(AddShortcut(list, "x", "https://" + std::string(3000, 'a')));
  EXPECT_TRUE(list.empty());
}

TEST(EgNtpShortcutsTest, AddRefusesDuplicateUrl) {
  base::ListValue list;
  EXPECT_TRUE(AddShortcut(list, "A", "https://a.example/"));
  // Same URL once canonicalised.
  EXPECT_FALSE(AddShortcut(list, "B", "https://A.example"));
  EXPECT_EQ(list.size(), 1u);
}

TEST(EgNtpShortcutsTest, ThirteenthAddIsRefused) {
  base::ListValue list = ListOf(eg::pref_names::kNtpShortcutsMax);
  ASSERT_EQ(list.size(), 12u);
  EXPECT_FALSE(AddShortcut(list, "13", "https://thirteen.example/"));
  EXPECT_EQ(list.size(), 12u);
}

TEST(EgNtpShortcutsTest, EmptyTitleBecomesHost) {
  base::ListValue list;
  EXPECT_TRUE(AddShortcut(list, "   ", "https://news.example.org/path"));
  EXPECT_EQ(ReadShortcuts(list)[0].title, "news.example.org");
}

TEST(EgNtpShortcutsTest, LongTitleIsCutTo100Chars) {
  base::ListValue list;
  EXPECT_TRUE(AddShortcut(list, std::string(150, 'x'), "https://a.example/"));
  EXPECT_EQ(ReadShortcuts(list)[0].title, std::string(100, 'x'));
}

TEST(EgNtpShortcutsTest, TitleCutNeverSplitsSurrogatePair) {
  // 99 ASCII chars, then U+1F600 (two UTF-16 units at positions 99 and 100).
  std::string title = std::string(99, 'x') + "\xF0\x9F\x98\x80" + "tail";
  EXPECT_EQ(CleanShortcutTitle(title, GURL("https://a.example/")),
            std::string(99, 'x'));
}

TEST(EgNtpShortcutsTest, TitleWhitespaceCollapsed) {
  EXPECT_EQ(CleanShortcutTitle("My\n\n  Bank", GURL("https://b.example/")),
            "My Bank");
}

TEST(EgNtpShortcutsTest, UpdateChangesTitleAndUrl) {
  base::ListValue list = ListOf(3);
  EXPECT_TRUE(UpdateShortcut(list, "https://site1.example/", "New",
                             "https://new.example/"));
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  ASSERT_EQ(shortcuts.size(), 3u);
  EXPECT_EQ(shortcuts[1].title, "New");
  EXPECT_EQ(shortcuts[1].url, "https://new.example/");
}

TEST(EgNtpShortcutsTest, UpdateKeepsSameUrl) {
  base::ListValue list = ListOf(2);
  EXPECT_TRUE(UpdateShortcut(list, "https://site0.example/", "Renamed",
                             "https://site0.example/"));
  EXPECT_EQ(ReadShortcuts(list)[0].title, "Renamed");
}

TEST(EgNtpShortcutsTest, UpdateRefusesMissingBadOrDuplicate) {
  base::ListValue list = ListOf(2);
  EXPECT_FALSE(UpdateShortcut(list, "https://missing.example/", "x",
                              "https://x.example/"));
  EXPECT_FALSE(UpdateShortcut(list, "https://site0.example/", "x",
                              "javascript:void(0)"));
  EXPECT_FALSE(UpdateShortcut(list, "https://site0.example/", "x",
                              "https://site1.example/"));
  EXPECT_EQ(Urls(list), std::vector<std::string>({"https://site0.example/",
                                                  "https://site1.example/"}));
}

TEST(EgNtpShortcutsTest, RemoveDeletesOnlyThatUrl) {
  base::ListValue list = ListOf(3);
  EXPECT_TRUE(RemoveShortcut(list, "https://site1.example/"));
  EXPECT_EQ(Urls(list), std::vector<std::string>({"https://site0.example/",
                                                  "https://site2.example/"}));
  EXPECT_FALSE(RemoveShortcut(list, "https://site1.example/"));
}

TEST(EgNtpShortcutsTest, MoveToEnd) {
  base::ListValue list = ListOf(3);
  EXPECT_TRUE(MoveShortcut(list, "https://site0.example/", 2));
  EXPECT_EQ(Urls(list), std::vector<std::string>({"https://site1.example/",
                                                  "https://site2.example/",
                                                  "https://site0.example/"}));
}

TEST(EgNtpShortcutsTest, MoveIndexIsClamped) {
  base::ListValue list = ListOf(3);
  EXPECT_TRUE(MoveShortcut(list, "https://site0.example/", 99));
  EXPECT_EQ(Urls(list).back(), "https://site0.example/");
  EXPECT_TRUE(MoveShortcut(list, "https://site2.example/", 0));
  EXPECT_EQ(Urls(list).front(), "https://site2.example/");
}

TEST(EgNtpShortcutsTest, MoveOfMissingUrlIsFalse) {
  base::ListValue list = ListOf(2);
  EXPECT_FALSE(MoveShortcut(list, "https://missing.example/", 0));
  EXPECT_EQ(Urls(list), std::vector<std::string>({"https://site0.example/",
                                                  "https://site1.example/"}));
}

TEST(EgNtpShortcutsTest, ReadSkipsBadEntries) {
  base::ListValue list;
  list.Append("not a dict");
  base::DictValue no_url;
  no_url.Set(kNtpShortcutTitleKey, "x");
  list.Append(std::move(no_url));
  base::DictValue js;
  js.Set(kNtpShortcutUrlKey, "javascript:alert(1)");
  list.Append(std::move(js));
  base::DictValue good;
  good.Set(kNtpShortcutUrlKey, "https://good.example/");
  list.Append(std::move(good));
  base::DictValue repeat;
  repeat.Set(kNtpShortcutUrlKey, "https://GOOD.example/");
  list.Append(std::move(repeat));
  std::vector<NtpShortcut> shortcuts = ReadShortcuts(list);
  ASSERT_EQ(shortcuts.size(), 1u);
  EXPECT_EQ(shortcuts[0].url, "https://good.example/");
  EXPECT_EQ(shortcuts[0].title, "good.example");
}

TEST(EgNtpShortcutsTest, HasShortcutComparesCanonically) {
  base::ListValue list = ListOf(1);
  EXPECT_TRUE(HasShortcut(list, GURL("https://SITE0.example")));
  EXPECT_FALSE(HasShortcut(list, GURL("https://other.example/")));
}

}  // namespace
}  // namespace eg::webui
