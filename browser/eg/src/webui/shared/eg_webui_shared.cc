// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"

#include "chrome/grit/eg_shared_rail_resources_map.h"
#include "chrome/grit/eg_shared_resources.h"
#include "content/public/browser/web_ui_data_source.h"

namespace eg::webui {

void AddSharedResources(content::WebUIDataSource* source) {
  source->AddResourcePath("eg-shared/tokens.css", IDR_EG_SHARED_TOKENS_CSS);
  source->AddResourcePath("eg-shared/global.css", IDR_EG_SHARED_GLOBAL_CSS);
  // Why one call: rail/BUILD.gn sets grd_resource_path_prefix =
  // "eg-shared/rail", so every map path is already the served path.
  source->AddResourcePaths(kEgSharedRailResources);
}

}  // namespace eg::webui
