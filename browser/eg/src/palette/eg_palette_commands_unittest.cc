// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Unit tests for the command palette search (build 6, D17).

#include "chrome/browser/eg/palette/eg_palette_commands.h"

#include <string>
#include <utility>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace eg::palette {

namespace {

using Kind = PaletteItem::Kind;

PaletteItem Item(Kind kind, std::u16string title, std::u16string hint,
                 std::string id) {
  return PaletteItem(kind, std::move(title), std::move(hint), u"",
                     std::move(id));
}

// Deliberately not in kind order, so the tests see the palette sort them.
std::vector<PaletteItem> Items() {
  return {
      Item(Kind::kTab, u"Inbox - Gmail", u"mail.google.com", "tab:0"),
      Item(Kind::kPage, u"Open Memory", u"xenon://memory", "page:memory"),
      Item(Kind::kProfile, u"Go to Work", u"Open", "profile:0"),
      Item(Kind::kAction, u"Free memory now", u"Put idle tabs to sleep",
           "action:free-memory"),
      Item(Kind::kPage, u"Open Shields", u"xenon://shields", "page:shields"),
      Item(Kind::kAction, u"Settings", u"Start-up, privacy, look and feel",
           "action:settings"),
      Item(Kind::kTab, u"Memory leaks explained", u"example.com", "tab:1"),
      Item(Kind::kProfile, u"Go to Shop", u"Closed", "profile:1"),
  };
}

std::vector<std::string> Ids(const std::vector<PaletteItem>& items) {
  std::vector<std::string> ids;
  for (const PaletteItem& item : items) {
    ids.push_back(item.id);
  }
  return ids;
}

}  // namespace

TEST(EgPaletteCommandsTest, EmptyQueryListsActionsPagesProfilesTabs) {
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u"")),
            (std::vector<std::string>{
                "action:free-memory", "action:settings", "page:memory",
                "page:shields", "profile:0", "profile:1", "tab:0", "tab:1"}));
}

TEST(EgPaletteCommandsTest, EmptyQueryShowsAtMostEightRows) {
  std::vector<PaletteItem> many = Items();
  for (int i = 0; i < 6; ++i) {
    many.push_back(Item(Kind::kAction, u"Action " +
                            std::u16string(1, static_cast<char16_t>(u'a' + i)),
                        u"", "action:" + std::to_string(i)));
  }
  const std::vector<PaletteItem> shown = FilterPaletteItems(many, u"  ");
  ASSERT_EQ(shown.size(), 8u);
  // Eight actions exist, so the first eight rows are all actions.
  for (const PaletteItem& item : shown) {
    EXPECT_EQ(item.kind, Kind::kAction) << item.id;
  }
  EXPECT_EQ(shown.front().id, "action:free-memory");
}

TEST(EgPaletteCommandsTest, MaxLimitsTheRows) {
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u"", 3)),
            (std::vector<std::string>{"action:free-memory", "action:settings",
                                      "page:memory"}));
  EXPECT_TRUE(FilterPaletteItems(Items(), u"", 0).empty());
}

TEST(EgPaletteCommandsTest, MatchesTitleIgnoringCase) {
  // "MEMORY": the tab's title starts with it (best rank); the action's and
  // the page's titles have it as a later word (next rank), where kind order
  // puts the action first.
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u"MEMORY")),
            (std::vector<std::string>{"tab:1", "action:free-memory",
                                      "page:memory"}));
}

TEST(EgPaletteCommandsTest, MatchesHint) {
  // Only the tab's host has "google".
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u"google")),
            (std::vector<std::string>{"tab:0"}));
  // "closed" is the hint of one profile.
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u" closed ")),
            (std::vector<std::string>{"profile:1"}));
}

TEST(EgPaletteCommandsTest, TitlePrefixBeatsHintAndKindOrderBreaksTies) {
  // "go": both profiles start with it (title prefix); the Gmail tab only has
  // it inside its hint ("mail.google.com": the word "google" starts with it).
  EXPECT_EQ(Ids(FilterPaletteItems(Items(), u"go")),
            (std::vector<std::string>{"profile:0", "profile:1", "tab:0"}));
}

TEST(EgPaletteCommandsTest, NoMatchReturnsNothing) {
  EXPECT_TRUE(FilterPaletteItems(Items(), u"zzz").empty());
  EXPECT_TRUE(FilterPaletteItems({}, u"").empty());
}

}  // namespace eg::palette
