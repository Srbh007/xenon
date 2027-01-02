// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/profiles/eg_profiles_ui.h"

#include <utility>

#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/profiles/eg_profiles_page_handler.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/grit/eg_profiles_resources.h"
#include "chrome/grit/eg_profiles_resources_map.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "ui/webui/webui_util.h"

namespace eg::webui {

EgProfilesUIConfig::EgProfilesUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kProfilesHost) {}

bool EgProfilesUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  // Why not guest or incognito: their changes would be lost or would leak
  // into real profiles. A temporary profile is a real profile: allowed.
  const Profile* profile = Profile::FromBrowserContext(browser_context);
  return profile && !profile->IsOffTheRecord() && !profile->IsGuestSession();
}

EgProfilesUI::EgProfilesUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  content::WebUIDataSource* source = content::WebUIDataSource::CreateAndAdd(
      Profile::FromWebUI(web_ui), kProfilesHost);
  // Why SetupWebUIDataSource: the Chromium default CSP with Trusted Types,
  // which Lit needs, and every generated file of resources/.
  // Why "::webui": inside eg::webui a bare "webui::" names this namespace.
  ::webui::SetupWebUIDataSource(source, kEgProfilesResources,
                              IDR_EG_PROFILES_EG_PROFILES_HTML);
  AddSharedResources(source);
}

EgProfilesUI::~EgProfilesUI() = default;

void EgProfilesUI::BindInterface(
    mojo::PendingReceiver<eg::mojom::ProfilesPageHandlerFactory> receiver) {
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgProfilesUI::CreateProfilesPageHandler(
    mojo::PendingRemote<eg::mojom::ProfilesPage> page,
    mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> handler) {
  // Why the original profile: an incognito window of a profile still marks
  // that profile as "This profile".
  Profile* profile = Profile::FromWebUI(web_ui())->GetOriginalProfile();
  handler_ = std::make_unique<EgProfilesPageHandler>(
      g_browser_process->profile_manager(), g_browser_process->local_state(),
      profile->GetPath(), std::move(page), std::move(handler));
}

WEB_UI_CONTROLLER_TYPE_IMPL(EgProfilesUI)

}  // namespace eg::webui
