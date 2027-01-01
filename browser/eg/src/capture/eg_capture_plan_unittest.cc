// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the pure part of the full-page screenshot (P5-08).

#include "chrome/browser/eg/capture/eg_capture_plan.h"

#include <stdint.h>

#include <optional>
#include <string>
#include <utility>

#include "base/json/json_reader.h"
#include "base/time/time.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::capture {

namespace {

base::Time::Exploded NewYear() {
  base::Time::Exploded t = {};
  t.year = 2027;
  t.month = 1;
  t.day_of_month = 1;
  t.hour = 9;
  t.minute = 5;
  t.second = 7;
  return t;
}

base::DictValue Metrics(double css_width,
                        double css_height,
                        double device_factor) {
  base::DictValue css;
  css.Set("width", css_width);
  css.Set("height", css_height);
  base::DictValue physical;
  physical.Set("width", css_width * device_factor);
  physical.Set("height", css_height * device_factor);
  base::DictValue result;
  result.Set("cssContentSize", std::move(css));
  result.Set("contentSize", std::move(physical));
  return result;
}

// Every clip must stay inside the physical limits.
void ExpectInsideLimits(const CaptureClip& clip, double factor) {
  const int w = PhysicalSide(clip.width, factor, clip.scale);
  const int h = PhysicalSide(clip.height, factor, clip.scale);
  EXPECT_LE(w, kMaxCaptureSide);
  EXPECT_LE(h, kMaxCaptureSide);
  EXPECT_LE(static_cast<int64_t>(w) * h, kMaxCapturePixels);
  EXPECT_GE(clip.scale, kMinCaptureScale);
  EXPECT_LE(clip.scale, 1.0);
}

}  // namespace

TEST(EgCapturePlanTest, FileName) {
  EXPECT_EQ("xenon-screenshot-news.test-20270101-090507.png",
            BuildFileName("news.test", NewYear()));
  EXPECT_EQ("xenon-screenshot-20270101-090507.png",
            BuildFileName("", NewYear()));
  EXPECT_EQ("xenon-screenshot----1--20270101-090507.png",
            BuildFileName("[::1]", NewYear()));
  const std::string long_host(100, 'a');
  EXPECT_EQ("xenon-screenshot-" + std::string(64, 'a') +
                "-20270101-090507.png",
            BuildFileName(long_host, NewYear()));
}

TEST(EgCapturePlanTest, ClipFromMetricsSmallPage) {
  std::optional<CaptureClip> clip =
      ClipFromLayoutMetrics(Metrics(1280.4, 5000, 1));
  ASSERT_TRUE(clip);
  EXPECT_EQ(1281, clip->width);
  EXPECT_EQ(5000, clip->height);
  EXPECT_EQ(1.0, clip->scale);
  EXPECT_FALSE(clip->truncated);

  EXPECT_FALSE(ClipFromLayoutMetrics(Metrics(0, 100, 1)));
  EXPECT_FALSE(ClipFromLayoutMetrics(base::DictValue()));
}

// At 200% Windows scaling a 12000 CSS px page is 24000 physical px tall:
// it must shrink, not exceed the texture side.
TEST(EgCapturePlanTest, ClipShrinksForHighDpi) {
  std::optional<CaptureClip> clip =
      ClipFromLayoutMetrics(Metrics(1280, 12000, 2));
  ASSERT_TRUE(clip);
  EXPECT_EQ(12000, clip->height);
  EXPECT_LT(clip->scale, 1.0);
  EXPECT_FALSE(clip->truncated);
  ExpectInsideLimits(*clip, 2);
}

// At 125% a very long page is cut once half size is reached.
TEST(EgCapturePlanTest, ClipCutsVeryLongPage) {
  std::optional<CaptureClip> clip =
      ClipFromLayoutMetrics(Metrics(1280, 90000, 1.25));
  ASSERT_TRUE(clip);
  EXPECT_EQ(kMinCaptureScale, clip->scale);
  EXPECT_TRUE(clip->truncated);
  EXPECT_LT(clip->height, 90000);
  ExpectInsideLimits(*clip, 1.25);
}

// A wide and tall page hits the area limit before either side limit.
TEST(EgCapturePlanTest, ClipKeepsAreaLimit) {
  std::optional<CaptureClip> clip = FitClip(8000, 16000, 1);
  ASSERT_TRUE(clip);
  EXPECT_LT(clip->scale, 1.0);
  ExpectInsideLimits(*clip, 1);

  clip = FitClip(16000, 16000, 3);
  ASSERT_TRUE(clip);
  EXPECT_TRUE(clip->truncated);
  ExpectInsideLimits(*clip, 3);
}

// Page zoom below 100% must not hide the real device scale.
TEST(EgCapturePlanTest, ClipUsesLargerFactorUnderZoom) {
  base::DictValue metrics = Metrics(1000, 15000, 1);
  base::DictValue viewport;
  viewport.Set("zoom", 0.5);
  metrics.Set("cssVisualViewport", std::move(viewport));
  std::optional<CaptureClip> clip = ClipFromLayoutMetrics(metrics);
  ASSERT_TRUE(clip);
  EXPECT_LT(clip->scale, 1.0);
  ExpectInsideLimits(*clip, 2);
}

TEST(EgCapturePlanTest, ParseResponse) {
  base::DictValue result;
  std::string error;
  EXPECT_EQ(ResponseKind::kOther,
            ParseResponse(R"({"method":"Page.frameNavigated"})", 2, &result,
                          &error));
  EXPECT_EQ(ResponseKind::kOther,
            ParseResponse(R"({"id":1,"result":{}})", 2, &result, &error));
  EXPECT_EQ(ResponseKind::kResult,
            ParseResponse(R"({"id":2,"result":{"data":"aGk="}})", 2, &result,
                          &error));
  ASSERT_TRUE(result.FindString("data"));
  EXPECT_EQ("aGk=", *result.FindString("data"));
  EXPECT_EQ(ResponseKind::kError,
            ParseResponse(R"({"id":2,"error":{"message":"nope"}})", 2,
                          &result, &error));
  EXPECT_EQ("nope", error);
  EXPECT_EQ(ResponseKind::kError,
            ParseResponse("not json", 2, &result, &error));
}

TEST(EgCapturePlanTest, IsReplyTo) {
  EXPECT_TRUE(IsReplyTo(R"({"id":2,"result":{}})", 2));
  EXPECT_TRUE(IsReplyTo(R"({"id":2})", 2));
  EXPECT_FALSE(IsReplyTo(R"({"id":20,"result":{}})", 2));
  EXPECT_FALSE(IsReplyTo(R"({"method":"Page.loadEventFired"})", 2));
  EXPECT_FALSE(IsReplyTo("", 2));
}

TEST(EgCapturePlanTest, Requests) {
  std::optional<base::DictValue> metrics = base::JSONReader::ReadDict(
      BuildLayoutMetricsRequest(), base::JSON_PARSE_RFC);
  ASSERT_TRUE(metrics);
  EXPECT_EQ(kLayoutMetricsId, metrics->FindInt("id"));

  CaptureClip clip;
  clip.width = 800;
  clip.height = 3000;
  std::optional<base::DictValue> shot = base::JSONReader::ReadDict(
      BuildScreenshotRequest(clip), base::JSON_PARSE_RFC);
  ASSERT_TRUE(shot);
  EXPECT_EQ(kScreenshotId, shot->FindInt("id"));
  ASSERT_TRUE(shot->FindStringByDottedPath("params.format"));
  EXPECT_EQ("png", *shot->FindStringByDottedPath("params.format"));
  EXPECT_EQ(3000, shot->FindIntByDottedPath("params.clip.height"));
  EXPECT_EQ(1.0, shot->FindDoubleByDottedPath("params.clip.scale"));
  EXPECT_EQ(true, shot->FindBoolByDottedPath("params.captureBeyondViewport"));
}

}  // namespace eg::capture
