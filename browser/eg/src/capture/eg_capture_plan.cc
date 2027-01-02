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

// Why a cap before the int cast: a broken reply must not overflow int.
constexpr double kMaxCssSide = 1e7;

// Why: device factors outside this range are not real screens.
constexpr double kMinDeviceFactor = 0.25;
constexpr double kMaxDeviceFactor = 8.0;

// Why 0.999: rounding each side up adds a few thousand pixels; aiming just
// under the limit keeps a fitting page from being cut for that.
constexpr double kAreaTarget = kMaxCapturePixels * 0.999;

bool Usable(double value) {
  return std::isfinite(value) && value >= 1.0;
}

int64_t PhysicalArea(int width, int height, double factor, double scale) {
  return static_cast<int64_t>(PhysicalSide(width, factor, scale)) *
         PhysicalSide(height, factor, scale);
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
  clip_dict.Set("scale", clip.scale);

  base::DictValue params;
  params.Set("format", "png");
  // Why: without it only the visible viewport is painted. Side effect: the
  // page's view is resized to the clip while it paints, so the page may see
  // a resize (and reflow) for a moment, then it is put back.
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

int PhysicalSide(int css_side, double device_factor, double scale) {
  return static_cast<int>(std::ceil(css_side * device_factor * scale));
}

std::optional<CaptureClip> FitClip(double css_width,
                                   double css_height,
                                   double device_factor) {
  if (!Usable(css_width) || !Usable(css_height)) {
    return std::nullopt;
  }
  const double factor =
      std::isfinite(device_factor)
          ? std::clamp(device_factor, kMinDeviceFactor, kMaxDeviceFactor)
          : 1.0;
  CaptureClip clip;
  clip.width = static_cast<int>(std::ceil(std::min(css_width, kMaxCssSide)));
  clip.height =
      static_cast<int>(std::ceil(std::min(css_height, kMaxCssSide)));

  // Why kMaxCaptureSide - 1: rounding up in PhysicalSide() must not step
  // past the limit.
  const double side_limit = kMaxCaptureSide - 1;
  const double physical_w = clip.width * factor;
  const double physical_h = clip.height * factor;
  double scale = std::min({1.0, side_limit / physical_w,
                           side_limit / physical_h,
                           std::sqrt(kAreaTarget / (physical_w * physical_h))});
  clip.scale = std::max(scale, kMinCaptureScale);

  // Still too big at the smallest scale: cut the page (right, then bottom).
  const double per_css = factor * clip.scale;
  // Why the epsilon: side_limit / per_css is often a whole number that
  // floating point lands just under.
  const int max_css_side =
      static_cast<int>(std::floor(side_limit / per_css + 1e-6));
  if (clip.width > max_css_side) {
    clip.width = max_css_side;
    clip.truncated = true;
  }
  if (clip.height > max_css_side) {
    clip.height = max_css_side;
    clip.truncated = true;
  }
  if (PhysicalArea(clip.width, clip.height, factor, clip.scale) >
      kMaxCapturePixels) {
    const int physical_width = PhysicalSide(clip.width, factor, clip.scale);
    clip.height = static_cast<int>(std::floor(
        static_cast<double>(kMaxCapturePixels / physical_width) / per_css));
    clip.truncated = true;
    // Why a loop: rounding up may still leave it a row over.
    while (clip.height > 1 &&
           PhysicalArea(clip.width, clip.height, factor, clip.scale) >
               kMaxCapturePixels) {
      --clip.height;
    }
  }
  return clip;
}

std::optional<CaptureClip> ClipFromLayoutMetrics(
    const base::DictValue& result) {
  const base::DictValue* css_size = result.FindDict("cssContentSize");
  if (!css_size) {
    return std::nullopt;
  }
  const double css_width = css_size->FindDouble("width").value_or(0);
  const double css_height = css_size->FindDouble("height").value_or(0);

  // contentSize is in physical pixels (159 inspector_page_agent.cc,
  // getLayoutMetrics), so its ratio to cssContentSize is device scale x page
  // zoom. page_handler.cc scales by the device scale alone; taking the
  // larger of the two readings never underestimates the bitmap.
  double factor = 1.0;
  const base::DictValue* physical_size = result.FindDict("contentSize");
  const double physical_width =
      physical_size ? physical_size->FindDouble("width").value_or(0) : 0;
  if (Usable(physical_width) && Usable(css_width)) {
    factor = physical_width / css_width;
    const double zoom =
        result.FindDoubleByDottedPath("cssVisualViewport.zoom").value_or(1.0);
    if (std::isfinite(zoom) && zoom > 0) {
      factor = std::max(factor, factor / zoom);
    }
  }
  return FitClip(css_width, css_height, factor);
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
