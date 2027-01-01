// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) full-page screenshot (P5-08, F8): the page context menu item
// "Full-page screenshot" captures the whole page (not only the visible part)
// as a PNG in the profile's download folder, then shows it in Explorer.
// Helium's own screenshot tool (sharing hub, kDesktopScreenshots) only
// captures a region of the viewport, so this adds the full-page capture
// through the same DevTools protocol call as DevTools' "Capture full size
// screenshot".

#ifndef CHROME_BROWSER_EG_CAPTURE_EG_FULL_PAGE_CAPTURE_H_
#define CHROME_BROWSER_EG_CAPTURE_EG_FULL_PAGE_CAPTURE_H_

#include <string>

namespace content {
class WebContents;
}  // namespace content

namespace eg::capture {

// Command id of the page context menu item. Why this value: Chromium and
// Helium (chrome_command_ids.h) use nothing in 56900-56999, and keeping it
// here means no edit to chrome_command_ids.h. Re-check that range on each
// Chromium or Helium rebase; a clash fails the build as a duplicate case in
// render_view_context_menu.cc's switches.
inline constexpr int kCommandIdFullPageScreenshot = 56900;

// The menu item's label. Why not a grd string: generated_resources.grd is
// shared by every UI change; an English label keeps this patch small.
std::u16string GetFullPageScreenshotLabel();

// True for a live web page (http, https or file) that can be captured, and
// only while DevTools is allowed by policy.
bool CanCaptureFullPage(content::WebContents* web_contents);

// Starts one capture of `web_contents`; it runs on its own and cleans up
// when done, on error, after a 30 s timeout, or when the tab closes. The
// user is told (a small dialog) on failure, timeout, or when the page was
// cut.
void CaptureFullPage(content::WebContents* web_contents);

}  // namespace eg::capture

#endif  // CHROME_BROWSER_EG_CAPTURE_EG_FULL_PAGE_CAPTURE_H_
