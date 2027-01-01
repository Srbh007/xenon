// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The one registry of Xenon WebUI pages (build 5 decision B5-D5). Chromium
// calls these two functions from one hunk each (webui/eg-webui-host.patch),
// so a new chrome://eg-* page never edits a Chromium file: it adds one line
// to each function in eg_webui_configs.cc instead.

#ifndef CHROME_BROWSER_EG_WEBUI_EG_WEBUI_CONFIGS_H_
#define CHROME_BROWSER_EG_WEBUI_EG_WEBUI_CONFIGS_H_

#include "mojo/public/cpp/bindings/binder_map.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace eg::webui {

// Adds the WebUIConfig of every EG page to content::WebUIConfigMap.
// Called at the end of RegisterChromeWebUIConfigs().
void RegisterWebUIConfigs();

// Registers the Mojo factory of every EG page, bound only in a frame of that
// page's WebUIController. Called from PopulateChromeWebUIFrameBinders().
void PopulateWebUIFrameBinders(
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map);

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_EG_WEBUI_CONFIGS_H_
