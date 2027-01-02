// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields controller (P3-17). See eg_shields_ui.h.

#include "chrome/browser/eg/webui/shields/eg_shields_ui.h"

#include <utility>

#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/shields/eg_shields_page_handler.h"
#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/eg_shields_resources.h"
#include "chrome/grit/eg_shields_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

namespace eg {

EgShieldsUIConfig::EgShieldsUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, webui::kShieldsHost) {}

EgShieldsUI::EgShieldsUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  // Why SetupWebUIDataSource: Chromium's default CSP (trusted types, no
  // inline script) for every EG page (rule B7).
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), webui::kShieldsHost);
  // Why ::webui: inside eg, webui:: names eg::webui (eg_webui_hosts.h).
  ::webui::SetupWebUIDataSource(source, kEgShieldsResources,
                                IDR_EG_SHIELDS_EG_SHIELDS_HTML);
  // tokens.css and global.css, linked from eg_shields.html.
  webui::AddSharedResources(source);
}

EgShieldsUI::~EgShieldsUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(EgShieldsUI)

void EgShieldsUI::BindInterface(
    mojo::PendingReceiver<mojom::ShieldsPageHandlerFactory> receiver) {
  // Why reset: a reload binds again on the same controller.
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgShieldsUI::CreateShieldsPageHandler(
    mojo::PendingRemote<mojom::ShieldsPage> page,
    mojo::PendingReceiver<mojom::ShieldsPageHandler> handler) {
  // Why the profile's own prefs: Shields settings are per profile; an
  // incognito page edits its own (throwaway) copy.
  page_handler_ = std::make_unique<EgShieldsPageHandler>(
      std::move(handler), std::move(page), Profile::FromWebUI(web_ui()),
      g_browser_process ? g_browser_process->local_state() : nullptr,
      CreateDefaultShieldsStats());
}

}  // namespace eg
