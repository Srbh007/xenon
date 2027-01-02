// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the theme mode and accent parsers and the route table
// (architecture 5.1).

#include <optional>
#include <set>
#include <string_view>

#include "chrome/browser/eg/ui/eg_routes.h"
#include "chrome/browser/eg/ui/eg_theme_mode.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg {
namespace {

TEST(EgThemeModeTest, ParsesKnownValuesAndFallsBackToSystem) {
  EXPECT_EQ(ParseThemeMode("light"), ThemeMode::kLight);
  EXPECT_EQ(ParseThemeMode("dark"), ThemeMode::kDark);
  EXPECT_EQ(ParseThemeMode("system"), ThemeMode::kSystem);
  // Why: a hand-edited or future value must never lock the browser in a mode.
  EXPECT_EQ(ParseThemeMode(""), ThemeMode::kSystem);
  EXPECT_EQ(ParseThemeMode("Dark"), ThemeMode::kSystem);
  EXPECT_EQ(ParseThemeMode("sepia"), ThemeMode::kSystem);
}

TEST(EgThemeModeTest, ModeStringRoundTrips) {
  for (ThemeMode mode :
       {ThemeMode::kSystem, ThemeMode::kLight, ThemeMode::kDark}) {
    EXPECT_EQ(ParseThemeMode(ThemeModeToString(mode)), mode);
  }
}

TEST(EgThemeModeTest, ParsesAccentHexOnly) {
  EXPECT_EQ(ParseAccent("#7C3AED"), SkColorSetRGB(0x7C, 0x3A, 0xED));
  EXPECT_EQ(ParseAccent("#7c3aed"), SkColorSetRGB(0x7C, 0x3A, 0xED));
  EXPECT_EQ(ParseAccent(""), std::nullopt);
  EXPECT_EQ(ParseAccent("7C3AED"), std::nullopt);
  EXPECT_EQ(ParseAccent("#7C3AE"), std::nullopt);
  EXPECT_EQ(ParseAccent("#+C3AED"), std::nullopt);
  EXPECT_EQ(ParseAccent("#0x3AED"), std::nullopt);
}

TEST(EgRoutesTest, IdsAreUniqueAndEveryRouteIsComplete) {
  std::set<std::string_view> ids;
  for (const Route& route : GetRoutes()) {
    EXPECT_TRUE(ids.insert(route.id).second) << route.id;
    EXPECT_TRUE(route.url.starts_with("chrome://")) << route.id;
    EXPECT_FALSE(route.title.empty()) << route.id;
    EXPECT_FALSE(route.label.empty()) << route.id;
    EXPECT_FALSE(route.icon.empty()) << route.id;
  }
  EXPECT_EQ(ids.size(), 10u);
}

TEST(EgRoutesTest, FindRoute) {
  const Route* memory = FindRoute("memory");
  ASSERT_NE(memory, nullptr);
  EXPECT_EQ(memory->url, "chrome://eg-memory");
  EXPECT_TRUE(memory->in_menu);
  const Route* picker = FindRoute("picker");
  ASSERT_NE(picker, nullptr);
  EXPECT_FALSE(picker->in_menu);
  EXPECT_EQ(FindRoute("nope"), nullptr);
}

}  // namespace
}  // namespace eg
