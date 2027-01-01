// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) full-page screenshot (P5-08, F8), pure part: the DevTools
// protocol messages it sends, how it reads the replies, the capture size and
// the PNG file name. No browser objects here, so it is unit tested alone.

#ifndef CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_
#define CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_

#include <stdint.h>

#include <optional>
#include <string>
#include <string_view>

#include "base/time/time.h"
#include "base/values.h"

namespace eg::capture {

// Protocol message ids; one capture sends each once.
inline constexpr int kLayoutMetricsId = 1;
inline constexpr int kScreenshotId = 2;

// Limits on the PNG's physical pixels. The bitmap is clip x device pixel
// factor x clip.scale (159 content/browser/devtools/protocol/
// page_handler.cc, CaptureScreenshot), so these apply after that factor.
// Why 16384: the compositor's largest texture side; a larger side gives a
// blank or failed capture. Why 64 MP: keeps the bitmap near 256 MiB.
inline constexpr int kMaxCaptureSide = 16384;
inline constexpr int64_t kMaxCapturePixels = 64 * 1024 * 1024;
// Why 0.5: below half size the text is unreadable; past that the page is
// cut instead of shrunk further.
inline constexpr double kMinCaptureScale = 0.5;

// The page area to capture, in CSS pixels from the top-left corner, and the
// clip.scale that keeps the PNG inside the limits above.
struct CaptureClip {
  int width = 0;
  int height = 0;
  double scale = 1.0;
  // True when part of the page is left out (the limits hit at
  // kMinCaptureScale).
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
// the screenshot reply is too large to parse on the UI thread just to learn
// whose reply it is. DevTools writes "id" first in every reply (159
// third_party/inspector_protocol/crdtp/dispatch.cc, ProtocolMessageResponse
// and ProtocolError::AppendSerialized); re-check on each rebase.
bool IsReplyTo(std::string_view json, int id);

// Reads one protocol message. On kResult, `result` holds the reply's result
// dict; on kError, `error` says why.
ResponseKind ParseResponse(std::string_view json,
                           int id,
                           base::DictValue* result,
                           std::string* error);

// Fits a `css_width` x `css_height` page whose CSS pixel becomes
// `device_factor` physical pixels: lowers scale (not below
// kMinCaptureScale), then cuts the page, so that each side is at most
// kMaxCaptureSide and the area at most kMaxCapturePixels. nullopt if a size
// is below 1 or not finite.
std::optional<CaptureClip> FitClip(double css_width,
                                   double css_height,
                                   double device_factor);

// The physical pixels one CSS side becomes, rounded up as page_handler.cc
// does.
int PhysicalSide(int css_side, double device_factor, double scale);

// The clip for a Page.getLayoutMetrics result: size from cssContentSize,
// device factor from contentSize (physical) over cssContentSize, divided by
// the page zoom when that is larger (conservative either way); nullopt if
// the size is missing, zero or not finite.
std::optional<CaptureClip> ClipFromLayoutMetrics(
    const base::DictValue& result);

// "xenon-screenshot-<host>-<yyyyMMdd-HHmmss>.png". The host keeps only
// [a-z0-9.-] (other characters become '-') and at most 64 characters; with
// no host the "<host>-" part is left out.
std::string BuildFileName(std::string_view host,
                          const base::Time::Exploded& local_time);

}  // namespace eg::capture

#endif  // CHROME_BROWSER_EG_CAPTURE_EG_CAPTURE_PLAN_H_
