// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/capture/eg_capture_plan.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/stringprintf.h"

namespace eg::capture {

namespace {

// Why a cap: a host name is at most 253 characters, and a long one would
// push the date out of sight in a file list.
constexpr size_t kMaxHostChars = 64;

// Why: WriteJson only fails on binary values or deep nesting, neither of
// which these small dicts have, so an empty string never reaches DevTools.
std::string ToJson(const base::DictValue& dict) {
  return base::WriteJson(dict).value_or(std::string());
}

// Rounds a CSS size up to whole pixels and caps it; 0 when it is unusable.
int ToSide(std::optional<double> value, bool* truncated) {
  if (!value || !std::isfinite(*value) || *value < 1.0) {
    return 0;
  }
  if (*value > kMaxCaptureSide) {
    *truncated = true;
    return kMaxCaptureSide;
  }
  return static_cast<int>(std::ceil(*value));
}

}  // namespace

std::string BuildLayoutMetricsRequest() {
  base::DictValue message;
  message.Set("id", kLayoutMetricsId);
  message.Set("method", "Page.getLayoutMetrics");
  return ToJson(message);
}

std::string BuildScreenshotRequest(const CaptureClip& clip) {
  base::DictValue clip_dict;
  clip_dict.Set("x", 0);
  clip_dict.Set("y", 0);
  clip_dict.Set("width", clip.width);
  clip_dict.Set("height", clip.height);
  clip_dict.Set("scale", 1);

  base::DictValue params;
  params.Set("format", "png");
  // Why: without it only the visible viewport is painted.
  params.Set("captureBeyondViewport", true);
  params.Set("fromSurface", true);
  params.Set("clip", std::move(clip_dict));

  base::DictValue message;
  message.Set("id", kScreenshotId);
  message.Set("method", "Page.captureScreenshot");
  message.Set("params", std::move(params));
  return ToJson(message);
}

bool IsReplyTo(std::string_view json, int id) {
  const std::string prefix = base::StringPrintf("{\"id\":%d", id);
  if (!json.starts_with(prefix)) {
    return false;
  }
  // Why: "id":2 must not match "id":20.
  const std::string_view rest = json.substr(prefix.size());
  return rest.starts_with(",") || rest.starts_with("}");
}

ResponseKind ParseResponse(std::string_view json,
                           int id,
                           base::DictValue* result,
                           std::string* error) {
  std::optional<base::DictValue> message =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!message) {
    *error = "reply is not a JSON object";
    return ResponseKind::kError;
  }
  // Why: events have no id, and replies to other requests are not ours.
  std::optional<int> message_id = message->FindInt("id");
  if (!message_id || *message_id != id) {
    return ResponseKind::kOther;
  }
  if (const base::DictValue* error_dict = message->FindDict("error")) {
    const std::string* text = error_dict->FindString("message");
    *error = text ? *text : "protocol error";
    return ResponseKind::kError;
  }
  base::DictValue* result_dict = message->FindDict("result");
  if (!result_dict) {
    *error = "reply has no result";
    return ResponseKind::kError;
  }
  *result = std::move(*result_dict);
  return ResponseKind::kResult;
}

std::optional<CaptureClip> ClipFromLayoutMetrics(
    const base::DictValue& result) {
  // Why the fallback: cssContentSize is in CSS pixels (what clip wants);
  // older replies only had contentSize.
  const base::DictValue* size = result.FindDict("cssContentSize");
  if (!size) {
    size = result.FindDict("contentSize");
  }
  if (!size) {
    return std::nullopt;
  }
  CaptureClip clip;
  clip.width = ToSide(size->FindDouble("width"), &clip.truncated);
  clip.height = ToSide(size->FindDouble("height"), &clip.truncated);
  if (clip.width == 0 || clip.height == 0) {
    return std::nullopt;
  }
  return clip;
}

std::string BuildFileName(std::string_view host,
                          const base::Time::Exploded& local_time) {
  std::string safe_host;
  for (char c : host.substr(0, std::min(host.size(), kMaxHostChars))) {
    const bool keep = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                      c == '.' || c == '-';
    safe_host.push_back(keep ? c : '-');
  }
  const std::string stamp = base::StringPrintf(
      "%04d%02d%02d-%02d%02d%02d", local_time.year, local_time.month,
      local_time.day_of_month, local_time.hour, local_time.minute,
      local_time.second);
  if (safe_host.empty()) {
    return "xenon-screenshot-" + stamp + ".png";
  }
  return "xenon-screenshot-" + safe_host + "-" + stamp + ".png";
}

}  // namespace eg::capture
