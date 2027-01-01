// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/password_manager/core/browser/leak_detection/eg/eg_hibp_range.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace eg::passwords {

namespace {

// SHA-1("password") = 5BAA61E4C9B93F3F0682250B6CF8331B7EE68FD8.
constexpr char kPasswordSuffix[] = "1E4C9B93F3F0682250B6CF8331B7EE68FD8";

}  // namespace

TEST(EgHibpRangeTest, HashSplitsIntoUppercasePrefixAndSuffix) {
  HibpHash hash = HashPasswordForHibp("password");
  EXPECT_EQ("5BAA6", hash.prefix);
  EXPECT_EQ(kPasswordSuffix, hash.suffix);
  EXPECT_EQ(kHibpPrefixLength, hash.prefix.size());
  EXPECT_EQ(kHibpSuffixLength, hash.suffix.size());
}

TEST(EgHibpRangeTest, HashUsesUtf8Bytes) {
  // SHA-1 of the UTF-8 bytes C3 A9 (e with an acute accent).
  EXPECT_EQ("BF15B", HashPasswordForHibp("\xC3\xA9").prefix);
}

TEST(EgHibpRangeTest, RangeUrlSendsOnlyThePrefix) {
  EXPECT_EQ(GURL("https://api.pwnedpasswords.com/range/5BAA6"),
            HibpRangeUrl("5BAA6"));
}

TEST(EgHibpRangeTest, FindsSuffixWithCount) {
  const std::string body =
      std::string("0018A45C4D1DEF81644B54AB7F969B88D65:1\r\n") +
      kPasswordSuffix + ":9659365\r\n" +
      "011053FD0102E94D6AE2F8B83D76FAF94F6:13\r\n";
  EXPECT_TRUE(HibpRangeContains(body, kPasswordSuffix));
}

TEST(EgHibpRangeTest, MatchIgnoresCaseAndLineEndings) {
  const std::string body =
      "1e4c9b93f3f0682250b6cf8331b7ee68fd8:3\n";  // LF only, lower case.
  EXPECT_TRUE(HibpRangeContains(body, kPasswordSuffix));
}

TEST(EgHibpRangeTest, PaddingRowWithZeroCountIsNotALeak) {
  const std::string body = std::string(kPasswordSuffix) + ":0\r\n";
  EXPECT_FALSE(HibpRangeContains(body, kPasswordSuffix));
}

TEST(EgHibpRangeTest, MissingSuffixOrBadInputIsNotALeak) {
  EXPECT_FALSE(HibpRangeContains(
      "0018A45C4D1DEF81644B54AB7F969B88D65:1\r\n", kPasswordSuffix));
  EXPECT_FALSE(HibpRangeContains("", kPasswordSuffix));
  EXPECT_FALSE(HibpRangeContains(std::string(kPasswordSuffix) + ":x\r\n",
                                 kPasswordSuffix));
  EXPECT_FALSE(HibpRangeContains(std::string(kPasswordSuffix) + "\r\n",
                                 kPasswordSuffix));
  // A suffix of the wrong length never matches.
  EXPECT_FALSE(HibpRangeContains("ABC:5\r\n", "ABC"));
}

}  // namespace eg::passwords
