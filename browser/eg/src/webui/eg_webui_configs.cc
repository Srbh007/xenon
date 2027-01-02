// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/eg_webui_configs.h"

#include <memory>

#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/web_ui_controller_interface_binder.h"
#include "content/public/browser/webui_config_map.h"
// EG-PAGES include: one line per page, sorted.
#include "chrome/browser/eg/webui/account/eg_account_ui.h"
#include "chrome/browser/eg/webui/memory/eg_memory_ui.h"
#include "chrome/browser/eg/webui/profiles/eg_profiles_ui.h"
#include "chrome/browser/eg/webui/shields/eg_shields_ui.h"
#include "chrome/browser/eg/webui/welcome/eg_welcome_ui.h"
// L2 newtab (build 6).
#include "chrome/browser/eg/webui/newtab/eg_newtab_ui.h"

namespace eg::webui {

void RegisterWebUIConfigs() {
  auto& map = content::WebUIConfigMap::GetInstance();
  // EG-PAGES config: one line per page.
  map.AddWebUIConfig(std::make_unique<EgProfilesUIConfig>());
  map.AddWebUIConfig(std::make_unique<EgWelcomeUIConfig>());
  map.AddWebUIConfig(std::make_unique<eg::EgMemoryUIConfig>());
  map.AddWebUIConfig(std::make_unique<eg::EgShieldsUIConfig>());
  map.AddWebUIConfig(std::make_unique<EgAccountUIConfig>());
  // L2 newtab (build 6).
  map.AddWebUIConfig(std::make_unique<EgNewTabUIConfig>());
}

void PopulateWebUIFrameBinders(
    mojo::BinderMapWithContext<content::RenderFrameHost*>* map) {
  // Why per controller type: a factory is reachable only from its own page,
  // never from a web page or another WebUI.
  // EG-PAGES binder: one line per page.
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::ProfilesPageHandlerFactory, EgProfilesUI>(map);
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::WelcomePageHandlerFactory, EgWelcomeUI>(map);
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::MemoryPageHandlerFactory, eg::EgMemoryUI>(map);
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::ShieldsPageHandlerFactory, eg::EgShieldsUI>(map);
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::AccountPageHandlerFactory, EgAccountUI>(map);
  // L2 newtab (build 6).
  content::RegisterWebUIControllerInterfaceBinder<
      eg::mojom::NewTabPageHandlerFactory, EgNewTabUI>(map);
}

}  // namespace eg::webui
