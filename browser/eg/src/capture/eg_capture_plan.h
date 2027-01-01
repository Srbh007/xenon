// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) full-page screenshot (P5-08, F8), pure part: the DevTools
// protocol messages it sends, how it reads the replies, the capture size and
// the PNG file name. No browser objects here, so it is unit tested alone.

#ifndef CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_
#define CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/time/time.h"
#include "base/values.h"

namespace eg::capture {

// Protocol message ids; one capture sends each once.
inline constexpr int kLayoutMetricsId = 1;
inline constexpr int kScreenshotId = 2;

// Why 16384: the compositor's largest texture side; taller pages are cut at
// this height rather than failing to capture at all.
inline constexpr int kMaxCaptureSide = 16384;

// The page area to capture, in CSS pixels from the top-left corner.
struct CaptureClip {
  int width = 0;
  int height = 0;
  // True when the page was taller or wider than kMaxCaptureSide.
  bool truncated = false;
};

// What one protocol message is, for the request `id` we wait on.
enum class ResponseKind {
  kOther,   // An event, or the reply to another id: ignore it.
  kResult,  // The reply to `id`; its "result" dict was filled in.
  kError,   // The reply to `id` is an error, or the message is not JSON.
};

// JSON for Page.getLayoutMetrics (gives the full content size).
std::string BuildLayoutMetricsRequest();

// JSON for Page.captureScreenshot of `clip` as PNG, beyond the viewport.
std::string BuildScreenshotRequest(const CaptureClip& clip);

// True when `json` is the reply to request `id`, without parsing it. Why:
// DevTools writes "id" first in every reply, and the screenshot reply is too
// large to parse on the UI thread just to learn whose reply it is.
bool IsReplyTo(std::string_view json, int id);

// Reads one protocol message. On kResult, `result` holds the reply's result
// dict; on kError, `error` says why.
ResponseKind ParseResponse(std::string_view json,
                           int id,
                           base::DictValue* result,
                           std::string* error);

// The clip for a Page.getLayoutMetrics result (cssContentSize, else
// contentSize), capped at kMaxCaptureSide; nullopt if the size is missing,
// zero or not finite.
std::optional<CaptureClip> ClipFromLayoutMetrics(
    const base::DictValue& result);

// "xenon-screenshot-<host>-<yyyyMMdd-HHmmss>.png". The host keeps only
// [a-z0-9.-] (other characters become '-') and at most 64 characters; with
// no host the "<host>-" part is left out.
std::string BuildFileName(std::string_view host,
                          const base::Time::Exploded& local_time);

}  // namespace eg::capture

#endif  // CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_
