// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for EgShieldsPageHandler's pure parts (P3-17, B6 R6): only http
// and https origins reach eg.shields.sites, always in serialized form; the
// week numbers the page shows; the filter list switch only changes a list
// that exists. No browser, no profile.

#include "chrome/browser/eg/webui/shields/eg_shields_page_handler.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg {
namespace {

namespace pn = pref_names;

// Stats with fixed numbers; the profile is never read.
class FakeShieldsStats : public EgShieldsStats {
 public:
  FakeShieldsStats(bool available, std::vector<uint32_t> days, uint32_t week)
      : available_(available), days_(std::move(days)), week_(week) {}
  ~FakeShieldsStats() override = default;

  bool IsAvailable() const override { return available_; }
  uint32_t GetBlockedTotal(const Profile* profile) const override { return 0; }
  uint32_t GetBlockedCount(const Profile* profile,
                           const std::string& origin) const override {
    return 0;
  }
  std::vector<uint32_t> GetDailyBlocked(const Profile* profile,
                                        int days) const override {
    last_days_asked_ = days;
    return days_;
  }
  uint32_t GetWeekBlocked(const Profile* profile) const override {
    return week_;
  }

  int last_days_asked() const { return last_days_asked_; }

 private:
  const bool available_;
  const std::vector<uint32_t> days_;
  const uint32_t week_;
  mutable int last_days_asked_ = 0;
};

base::ListValue TwoLists() {
  base::ListValue lists;
  lists.Append(base::DictValue()
                   .Set(pn::kFilterListId, "easylist")
                   .Set(pn::kFilterListEnabled, true)
                   .Set(pn::kFilterListSizeKb, 1200));
  lists.Append(base::DictValue()
                   .Set(pn::kFilterListId, "easylist-cookie")
                   .Set(pn::kFilterListEnabled, true));
  return lists;
}

TEST(EgShieldsPageHandlerTest, KeepsHttpsOrigin) {
  EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin("https://electroglobal.in"),
            std::optional<std::string>("https://electroglobal.in"));
}

TEST(EgShieldsPageHandlerTest, DropsPathQueryAndFragment) {
  EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin(
                "https://shop.electroglobal.in/cart?id=1#top"),
            std::optional<std::string>("https://shop.electroglobal.in"));
}

TEST(EgShieldsPageHandlerTest, LowercasesHostAndKeepsPort) {
  EXPECT_EQ(
      EgShieldsPageHandler::NormalizeOrigin("HTTP://ElectroGlobal.IN:8080/"),
      std::optional<std::string>("http://electroglobal.in:8080"));
}

TEST(EgShieldsPageHandlerTest, DropsDefaultPort) {
  EXPECT_EQ(
      EgShieldsPageHandler::NormalizeOrigin("https://electroglobal.in:443"),
      std::optional<std::string>("https://electroglobal.in"));
}

TEST(EgShieldsPageHandlerTest, RejectsOtherSchemesAndJunk) {
  for (const char* input :
       {"", "electroglobal.in", "ftp://electroglobal.in", "chrome://settings",
        "file:///C:/x.html", "javascript:alert(1)", "data:text/html,x",
        "https://", "about:blank"}) {
    EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin(input), std::nullopt)
        << input;
  }
}

TEST(EgShieldsPageHandlerTest, RejectsTooLongHostOrInput) {
  // 63-character labels: 4 of them make a 255-character host (over 253).
  const std::string label(63, 'a');
  const std::string long_host =
      label + "." + label + "." + label + "." + label;
  EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin("https://" + long_host),
            std::nullopt);
  const std::string ok_host = label + "." + label + "." + label + ".in";
  EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin("https://" + ok_host),
            std::optional<std::string>("https://" + ok_host));
  const std::string long_input =
      "https://electroglobal.in/" + std::string(2048, 'x');
  EXPECT_EQ(EgShieldsPageHandler::NormalizeOrigin(long_input), std::nullopt);
}

TEST(EgShieldsPageHandlerTest, WeekHasSevenDaysTodayLast) {
  FakeShieldsStats stats(true, {1, 2, 3, 4, 5, 6, 7}, 28);
  mojom::ShieldsPageData data;
  EgShieldsPageHandler::FillWeek(stats, nullptr, data);
  EXPECT_EQ(stats.last_days_asked(), 7);
  EXPECT_EQ(data.last_7_days, (std::vector<uint32_t>{1, 2, 3, 4, 5, 6, 7}));
  EXPECT_EQ(data.week_total, 28u);
}

TEST(EgShieldsPageHandlerTest, WeekPadsMissingOlderDaysWithZero) {
  FakeShieldsStats stats(true, {9, 4}, 13);
  mojom::ShieldsPageData data;
  EgShieldsPageHandler::FillWeek(stats, nullptr, data);
  EXPECT_EQ(data.last_7_days, (std::vector<uint32_t>{0, 0, 0, 0, 0, 9, 4}));
  EXPECT_EQ(data.week_total, 13u);
}

TEST(EgShieldsPageHandlerTest, WeekKeepsNewestSevenOfALongerList) {
  FakeShieldsStats stats(true, {100, 1, 2, 3, 4, 5, 6, 7}, 28);
  mojom::ShieldsPageData data;
  EgShieldsPageHandler::FillWeek(stats, nullptr, data);
  EXPECT_EQ(data.last_7_days, (std::vector<uint32_t>{1, 2, 3, 4, 5, 6, 7}));
}

TEST(EgShieldsPageHandlerTest, WeekIsZeroWhenCountsAreNotAvailable) {
  FakeShieldsStats stats(false, {5, 5, 5}, 15);
  mojom::ShieldsPageData data;
  data.week_total = 99;
  EgShieldsPageHandler::FillWeek(stats, nullptr, data);
  EXPECT_EQ(data.last_7_days, std::vector<uint32_t>(7, 0));
  EXPECT_EQ(data.week_total, 0u);
  EXPECT_EQ(stats.last_days_asked(), 0);
}

TEST(EgShieldsPageHandlerTest, WeekWithNoRecordIsSevenZeros) {
  FakeShieldsStats stats(true, {}, 0);
  mojom::ShieldsPageData data;
  EgShieldsPageHandler::FillWeek(stats, nullptr, data);
  EXPECT_EQ(data.last_7_days, std::vector<uint32_t>(7, 0));
  EXPECT_EQ(data.week_total, 0u);
}

TEST(EgShieldsPageHandlerTest, FilterListSwitchChangesOnlyThatList) {
  base::ListValue lists = TwoLists();
  EXPECT_TRUE(EgShieldsPageHandler::SetFilterListEnabledInList(
      lists, "easylist-cookie", false));
  EXPECT_EQ(lists[1].GetDict().FindBool(pn::kFilterListEnabled), false);
  EXPECT_EQ(lists[0].GetDict().FindBool(pn::kFilterListEnabled), true);
  EXPECT_EQ(lists[0].GetDict().FindInt(pn::kFilterListSizeKb), 1200);
  EXPECT_TRUE(EgShieldsPageHandler::SetFilterListEnabledInList(
      lists, "easylist-cookie", true));
  EXPECT_EQ(lists[1].GetDict().FindBool(pn::kFilterListEnabled), true);
}

TEST(EgShieldsPageHandlerTest, FilterListSwitchRejectsUnknownOrBadIds) {
  const std::string too_long(
      EgShieldsPageHandler::kMaxFilterListIdLength + 1, 'a');
  for (const std::string& id :
       {std::string(), std::string("nope"), std::string("EasyList"),
        std::string("easylist "), too_long}) {
    base::ListValue lists = TwoLists();
    EXPECT_FALSE(
        EgShieldsPageHandler::SetFilterListEnabledInList(lists, id, false))
        << id;
    EXPECT_EQ(lists, TwoLists()) << id;
  }
}

TEST(EgShieldsPageHandlerTest, FilterListSwitchSkipsMalformedEntries) {
  base::ListValue lists;
  lists.Append("easylist");
  lists.Append(base::DictValue().Set(pn::kFilterListEnabled, true));
  lists.Append(base::DictValue()
                   .Set(pn::kFilterListId, "easylist")
                   .Set(pn::kFilterListEnabled, true));
  EXPECT_TRUE(EgShieldsPageHandler::SetFilterListEnabledInList(
      lists, "easylist", false));
  EXPECT_EQ(lists[0].GetString(), "easylist");
  EXPECT_EQ(lists[1].GetDict().FindBool(pn::kFilterListEnabled), true);
  EXPECT_EQ(lists[2].GetDict().FindBool(pn::kFilterListEnabled), false);
}

}  // namespace
}  // namespace eg
