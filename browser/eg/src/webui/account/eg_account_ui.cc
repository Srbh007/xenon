// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/eg_account_ui.h"

#include <utility>

#include "chrome/browser/eg/webui/account/eg_account_page_handler.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/eg_account_resources.h"
#include "chrome/grit/eg_account_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

namespace eg::webui {

EgAccountUIConfig::EgAccountUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kAccountHost) {}

EgAccountUI::EgAccountUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kAccountHost);
  // Why SetupWebUIDataSource: the Chromium default CSP with Trusted Types,
  // which Lit needs, and every generated file of resources/.
  ::webui::SetupWebUIDataSource(source, kEgAccountResources,
                                IDR_EG_ACCOUNT_EG_ACCOUNT_HTML);
  AddSharedResources(source);
}

EgAccountUI::~EgAccountUI() = default;

void EgAccountUI::BindInterface(
    mojo::PendingReceiver<eg::mojom::AccountPageHandlerFactory> receiver) {
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgAccountUI::CreateAccountPageHandler(
    mojo::PendingRemote<eg::mojom::AccountPage> page,
    mojo::PendingReceiver<eg::mojom::AccountPageHandler> handler) {
  handler_ = std::make_unique<eg::account::EgAccountPageHandler>(
      Profile::FromWebUI(web_ui()), std::move(page), std::move(handler));
}

WEB_UI_CONTROLLER_TYPE_IMPL(EgAccountUI)

}  // namespace eg::webui
