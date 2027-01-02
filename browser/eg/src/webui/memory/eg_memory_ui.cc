// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory controller (P3-17). See eg_memory_ui.h.

#include "chrome/browser/eg/webui/memory/eg_memory_ui.h"

#include <utility>

#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/memory/eg_memory_page_handler.h"
#include "chrome/browser/eg/webui/memory/eg_memory_source.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/eg_memory_resources.h"
#include "chrome/grit/eg_memory_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

namespace eg {

EgMemoryUIConfig::EgMemoryUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, webui::kMemoryHost) {}

bool EgMemoryUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  return true;
}

EgMemoryUI::EgMemoryUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  // Why SetupWebUIDataSource: Chromium's default CSP (trusted types, no
  // inline script) for every EG page (rule B7).
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), webui::kMemoryHost);
  // Why ::webui: inside eg, webui:: names eg::webui (eg_webui_hosts.h).
  ::webui::SetupWebUIDataSource(source, kEgMemoryResources,
                                IDR_EG_MEMORY_EG_MEMORY_HTML);
  // tokens.css and global.css, linked from eg_memory.html.
  webui::AddSharedResources(source);
}

EgMemoryUI::~EgMemoryUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(EgMemoryUI)

void EgMemoryUI::BindInterface(
    mojo::PendingReceiver<mojom::MemoryPageHandlerFactory> receiver) {
  // Why reset: a reload binds again on the same controller.
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgMemoryUI::CreateMemoryPageHandler(
    mojo::PendingRemote<mojom::MemoryPage> page,
    mojo::PendingReceiver<mojom::MemoryPageHandler> handler) {
  page_handler_ = std::make_unique<EgMemoryPageHandler>(
      std::move(handler), std::move(page), Profile::FromWebUI(web_ui()),
      web_ui()->GetWebContents(), CreateDefaultMemorySource());
}

}  // namespace eg
