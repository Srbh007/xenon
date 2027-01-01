// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/welcome/eg_welcome_ui.h"

#include <utility>

#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/eg/webui/welcome/eg_welcome_importer.h"
#include "chrome/browser/eg/webui/welcome/eg_welcome_page_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/eg_welcome_resources.h"
#include "chrome/grit/eg_welcome_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

namespace eg::webui {

EgWelcomeUIConfig::EgWelcomeUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kWelcomeHost) {}

EgWelcomeUI::EgWelcomeUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kWelcomeHost);
  // Why the Chromium default CSP (rule B7): SetupWebUIDataSource keeps it;
  // the page loads only its own module and the shared EG styles.
  ::webui::SetupWebUIDataSource(source, kEgWelcomeResources,
                                IDR_EG_WELCOME_EG_WELCOME_HTML);
  AddSharedResources(source);
}

EgWelcomeUI::~EgWelcomeUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(EgWelcomeUI)

void EgWelcomeUI::BindInterface(
    mojo::PendingReceiver<eg::mojom::WelcomePageHandlerFactory> receiver) {
  // Why reset: a reload binds a new factory in the same controller.
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgWelcomeUI::CreateWelcomePageHandler(
    mojo::PendingRemote<eg::mojom::WelcomePage> page,
    mojo::PendingReceiver<eg::mojom::WelcomePageHandler> handler) {
  Profile* profile = Profile::FromWebUI(web_ui());
  handler_ = std::make_unique<eg::welcome::EgWelcomePageHandler>(
      std::move(handler), std::move(page), profile,
      eg::welcome::WelcomeImporter::Create(profile));
}

}  // namespace eg::webui
