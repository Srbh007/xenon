// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) per-site Shields switch (P5-01, F37). The site-info button at
// the left of the address bar opens Chromium's page info bubble; this row in
// it shows how many requests were blocked on the page and lets the user pick
// Standard, Strict or Off for the site (pref eg.shields.sites). Changing the
// mode saves it and reloads the page so the blocker applies it.

#ifndef CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_PAGE_INFO_ROW_H_
#define CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_PAGE_INFO_ROW_H_

#include <memory>

#include "ui/base/models/image_model.h"

class GURL;

namespace content {
class WebContents;
}

namespace views {
class View;
}

namespace eg::shields_ui {

// Returns the Shields row for `site_url` shown in `web_contents`, or null
// when the page can't have a per-site mode (not http(s), no contents).
// `on_icon` and `off_icon` are the page info bubble's own shield icons, so
// the row matches the bubble's icon size and colour.
std::unique_ptr<views::View> CreateShieldsPageInfoRow(
    content::WebContents* web_contents,
    const GURL& site_url,
    const ui::ImageModel& on_icon,
    const ui::ImageModel& off_icon);

}  // namespace eg::shields_ui

#endif  // CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_PAGE_INFO_ROW_H_
