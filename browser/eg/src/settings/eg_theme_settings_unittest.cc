// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for ThemeSettingsFromDict: what the Settings page may save.

#include "chrome/browser/eg/settings/eg_theme_settings.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg {
namespace {

base::DictValue ValidDict() {
  base::ListValue buttons;
  buttons.Append("ram_meter");
  buttons.Append("shields");
  return base::DictValue()
      .Set(kThemeKeyMode, "dark")
      .Set(kThemeKeyAccent, "#0E7C66")
      .Set(kThemeKeyDensity, "compact")
      .Set(kThemeKeyRadius, "round")
      .Set(kThemeKeyFontScale, 110)
      .Set(kThemeKeyToolbarButtons, std::move(buttons));
}

TEST(EgThemeSettingsTest, ValidDictParsesAndLowersAccent) {
  std::optional<ThemeSettings> s = ThemeSettingsFromDict(ValidDict());
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ("dark", s->mode);
  EXPECT_EQ("#0e7c66", s->accent);
  EXPECT_EQ(110, s->font_scale);
  ASSERT_EQ(2u, s->toolbar_buttons.size());
  EXPECT_EQ("shields", s->toolbar_buttons[1]);
}

TEST(EgThemeSettingsTest, RoundTripsThroughDict) {
  std::optional<ThemeSettings> s = ThemeSettingsFromDict(ValidDict());
  ASSERT_TRUE(s.has_value());
  std::optional<ThemeSettings> again =
      ThemeSettingsFromDict(ThemeSettingsToDict(*s));
  ASSERT_TRUE(again.has_value());
  EXPECT_EQ(s->accent, again->accent);
  EXPECT_EQ(s->toolbar_buttons, again->toolbar_buttons);
}

TEST(EgThemeSettingsTest, RejectsBadValues) {
  EXPECT_FALSE(ThemeSettingsFromDict(ValidDict().Set(kThemeKeyMode, "blue")));
  EXPECT_FALSE(ThemeSettingsFromDict(ValidDict().Set(kThemeKeyAccent, "red")));
  EXPECT_FALSE(
      ThemeSettingsFromDict(ValidDict().Set(kThemeKeyAccent, "#0E7C6G")));
  EXPECT_FALSE(
      ThemeSettingsFromDict(ValidDict().Set(kThemeKeyDensity, "roomy")));
  EXPECT_FALSE(ThemeSettingsFromDict(ValidDict().Set(kThemeKeyRadius, "")));
  EXPECT_FALSE(ThemeSettingsFromDict(ValidDict().Set(
      kThemeKeyFontScale, pref_names::kThemeFontScaleMin - 1)));
  EXPECT_FALSE(ThemeSettingsFromDict(ValidDict().Set(
      kThemeKeyFontScale, pref_names::kThemeFontScaleMax + 1)));
  base::DictValue missing = ValidDict();
  missing.Remove(kThemeKeyRadius);
  EXPECT_FALSE(ThemeSettingsFromDict(missing));
}

TEST(EgThemeSettingsTest, RejectsBadToolbarLists) {
  base::ListValue dup;
  dup.Append("shields");
  dup.Append("shields");
  EXPECT_FALSE(ThemeSettingsFromDict(
      ValidDict().Set(kThemeKeyToolbarButtons, std::move(dup))));
  base::ListValue bad_id;
  bad_id.Append("Shields!");
  EXPECT_FALSE(ThemeSettingsFromDict(
      ValidDict().Set(kThemeKeyToolbarButtons, std::move(bad_id))));
  base::ListValue too_many;
  for (size_t i = 0; i <= kToolbarButtonsMax; ++i) {
    too_many.Append("b" + std::to_string(i));
  }
  EXPECT_FALSE(ThemeSettingsFromDict(
      ValidDict().Set(kThemeKeyToolbarButtons, std::move(too_many))));
}

}  // namespace
}  // namespace eg
