// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the pure part of the full-page screenshot (P5-08).

#include "chrome/browser/eg/capture/eg_capture_plan.h"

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

base::DictValue Metrics(double width, double height) {
  base::DictValue size;
  size.Set("width", width);
  size.Set("height", height);
  base::DictValue result;
  result.Set("cssContentSize", std::move(size));
  return result;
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

TEST(EgCapturePlanTest, ClipFromMetrics) {
  std::optional<CaptureClip> clip = ClipFromLayoutMetrics(Metrics(1280.4, 5000));
  ASSERT_TRUE(clip);
  EXPECT_EQ(1281, clip->width);
  EXPECT_EQ(5000, clip->height);
  EXPECT_FALSE(clip->truncated);

  clip = ClipFromLayoutMetrics(Metrics(1280, 90000));
  ASSERT_TRUE(clip);
  EXPECT_EQ(kMaxCaptureSide, clip->height);
  EXPECT_TRUE(clip->truncated);

  EXPECT_FALSE(ClipFromLayoutMetrics(Metrics(0, 100)));
  EXPECT_FALSE(ClipFromLayoutMetrics(base::DictValue()));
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
  EXPECT_EQ(true, shot->FindBoolByDottedPath("params.captureBeyondViewport"));
}

}  // namespace eg::capture
