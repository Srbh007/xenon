// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the eg.toolbar.buttons reader (P5-09).

#include "chrome/browser/eg/toolbar/eg_toolbar_buttons.h"

#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::toolbar {

namespace {

base::ListValue DefaultList() {
  base::ListValue list;
  list.Append(kButtonRamMeter);
  list.Append(kButtonShields);
  list.Append(kButtonProfiles);
  list.Append(kButtonDownloads);
  return list;
}

}  // namespace

TEST(EgToolbarButtonsTest, DefaultListShowsEveryButton) {
  const base::ListValue list = DefaultList();
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kRamMeter));
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kShields));
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kProfiles));
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kDownloads));
}

TEST(EgToolbarButtonsTest, MissingButtonIsHidden) {
  base::ListValue list;
  list.Append(kButtonShields);
  EXPECT_FALSE(IsButtonListed(list, ToolbarButtonId::kRamMeter));
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kShields));
}

TEST(EgToolbarButtonsTest, NonStringAndUnknownEntriesAreIgnored) {
  base::ListValue list;
  list.Append(7);
  list.Append("not_a_button");
  list.Append(base::DictValue());
  list.Append(kButtonProfiles);
  EXPECT_FALSE(IsButtonListed(list, ToolbarButtonId::kRamMeter));
  EXPECT_TRUE(IsButtonListed(list, ToolbarButtonId::kProfiles));
}

TEST(EgToolbarButtonsTest, NamesRoundTrip) {
  for (ToolbarButtonId button :
       {ToolbarButtonId::kRamMeter, ToolbarButtonId::kShields,
        ToolbarButtonId::kProfiles, ToolbarButtonId::kDownloads}) {
    EXPECT_EQ(ToolbarButtonFromName(ToolbarButtonName(button)), button);
  }
  EXPECT_EQ(ToolbarButtonFromName("tab_search"), std::nullopt);
}

TEST(EgToolbarButtonsTest, NullPrefsMeansShown) {
  EXPECT_TRUE(IsToolbarButtonShown(nullptr, ToolbarButtonId::kDownloads));
}

}  // namespace eg::toolbar
