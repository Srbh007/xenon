// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for EgShieldsPageHandler::NormalizeOrigin (P3-17): only http and
// https origins reach eg.shields.sites, always in serialized form.

#include "chrome/browser/eg/webui/shields/eg_shields_page_handler.h"

#include <optional>
#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace eg {
namespace {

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

}  // namespace
}  // namespace eg
