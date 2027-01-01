// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What every chrome://eg-* page shares (rule B7): design/tokens.css and
// design/global.css, served from each page's own origin so the default
// WebUI CSP needs no change.

#ifndef CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_
#define CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_

namespace content {
class WebUIDataSource;
}  // namespace content

namespace eg::webui {

// Adds eg-shared/tokens.css and eg-shared/global.css to `source`. A page
// links both from its .html before its own script.
void AddSharedResources(content::WebUIDataSource* source);

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_
