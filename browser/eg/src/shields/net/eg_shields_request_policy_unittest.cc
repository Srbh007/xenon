// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the request proxy's decisions (P3-06): request type names and
// block / redirect / allow per Shields mode.

#include "chrome/browser/eg/shields/net/eg_shields_request_policy.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace eg::shields {

namespace {

using Destination = network::mojom::RequestDestination;

ShieldsEngineAnswer Answer(bool matched,
                           bool important = false,
                           bool has_redirect = false) {
  ShieldsEngineAnswer answer;
  answer.matched = matched;
  answer.important = important;
  answer.has_redirect = has_redirect;
  return answer;
}

}  // namespace

TEST(EgShieldsRequestPolicyTest, RequestTypes) {
  EXPECT_EQ("main_frame", RequestTypeFor(Destination::kDocument, true));
  EXPECT_EQ("sub_frame", RequestTypeFor(Destination::kDocument, false));
  EXPECT_EQ("sub_frame", RequestTypeFor(Destination::kIframe, false));
  EXPECT_EQ("script", RequestTypeFor(Destination::kScript, false));
  EXPECT_EQ("script", RequestTypeFor(Destination::kWorker, false));
  EXPECT_EQ("stylesheet", RequestTypeFor(Destination::kStyle, false));
  EXPECT_EQ("image", RequestTypeFor(Destination::kImage, false));
  EXPECT_EQ("font", RequestTypeFor(Destination::kFont, false));
  EXPECT_EQ("media", RequestTypeFor(Destination::kVideo, false));
  EXPECT_EQ("object", RequestTypeFor(Destination::kEmbed, false));
  EXPECT_EQ("ping", RequestTypeFor(Destination::kReport, false));
  EXPECT_EQ("xmlhttprequest", RequestTypeFor(Destination::kEmpty, false));
  EXPECT_EQ("other", RequestTypeFor(Destination::kManifest, false));
}

TEST(EgShieldsRequestPolicyTest, DocumentTypes) {
  EXPECT_TRUE(IsDocumentRequestType("main_frame"));
  EXPECT_TRUE(IsDocumentRequestType("sub_frame"));
  EXPECT_FALSE(IsDocumentRequestType("script"));
}

TEST(EgShieldsRequestPolicyTest, OffAndNoMatchAllow) {
  EXPECT_EQ(ShieldsAction::kAllow,
            DecideRequest(ShieldsMode::kOff, "script", false, Answer(true)));
  EXPECT_EQ(ShieldsAction::kAllow,
            DecideRequest(ShieldsMode::kStrict, "script", false,
                          Answer(false)));
}

TEST(EgShieldsRequestPolicyTest, StandardSparesFirstParty) {
  EXPECT_EQ(ShieldsAction::kBlock,
            DecideRequest(ShieldsMode::kStandard, "script", false,
                          Answer(true)));
  EXPECT_EQ(ShieldsAction::kAllow,
            DecideRequest(ShieldsMode::kStandard, "script", true,
                          Answer(true)));
  EXPECT_EQ(ShieldsAction::kAllow,
            DecideRequest(ShieldsMode::kStandard, "main_frame", true,
                          Answer(true)));
  // $important still applies to a site's own requests.
  EXPECT_EQ(ShieldsAction::kBlock,
            DecideRequest(ShieldsMode::kStandard, "script", true,
                          Answer(true, /*important=*/true)));
}

TEST(EgShieldsRequestPolicyTest, StrictBlocksFirstPartyAndPages) {
  EXPECT_EQ(ShieldsAction::kBlock,
            DecideRequest(ShieldsMode::kStrict, "script", true, Answer(true)));
  EXPECT_EQ(ShieldsAction::kBlock,
            DecideRequest(ShieldsMode::kStrict, "main_frame", true,
                          Answer(true)));
}

TEST(EgShieldsRequestPolicyTest, RedirectOnlyForSubresources) {
  EXPECT_EQ(ShieldsAction::kRedirect,
            DecideRequest(ShieldsMode::kStandard, "script", false,
                          Answer(true, false, /*has_redirect=*/true)));
  EXPECT_EQ(ShieldsAction::kBlock,
            DecideRequest(ShieldsMode::kStrict, "sub_frame", false,
                          Answer(true, false, /*has_redirect=*/true)));
}

}  // namespace eg::shields
