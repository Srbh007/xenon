// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// What every chrome://eg-* page shares (rule B7): design/tokens.css and
// design/global.css, and the shared Lit elements of rail/ (page shell, side
// rail, toast; B6-D15), served from each page's own origin so the default
// WebUI CSP needs no change.

#ifndef CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_
#define CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_

namespace content {
class WebUIDataSource;
}  // namespace content

namespace eg::webui {

// Adds eg-shared/tokens.css and eg-shared/global.css to `source`, and every
// file of rail/ at eg-shared/rail/<file>.js (eg_page_shell.js, eg_rail.js,
// eg_toast.js and their modules). A page links both CSS files from its .html
// before its own script and imports '/eg-shared/rail/eg_page_shell.js'.
void AddSharedResources(content::WebUIDataSource* source);

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_SHARED_EG_WEBUI_SHARED_H_
