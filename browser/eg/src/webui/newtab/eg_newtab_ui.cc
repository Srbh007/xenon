// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/newtab/eg_newtab_ui.h"

#include <memory>
#include <utility>

#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/eg/webui/newtab/eg_newtab_page_handler.h"
#include "chrome/browser/eg/webui/shared/eg_webui_shared.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/webui/favicon_source.h"
#include "chrome/grit/eg_newtab_resources.h"
#include "chrome/grit/eg_newtab_resources_map.h"
#include "components/favicon_base/favicon_url_parser.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "ui/webui/webui_util.h"

namespace eg::webui {

EgNewTabUIConfig::EgNewTabUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kNewTabHost) {}

bool EgNewTabUIConfig::IsWebUIEnabled(
    content::BrowserContext* browser_context) {
  // Why not guest or incognito: they keep Chromium's own incognito and
  // guest new tab pages (B6-D6); nothing of a real profile shows there.
  const Profile* profile = Profile::FromBrowserContext(browser_context);
  return profile && !profile->IsOffTheRecord() && !profile->IsGuestSession();
}

EgNewTabUI::EgNewTabUI(content::WebUI* web_ui)
    : ui::MojoWebUIController(web_ui) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kNewTabHost);
  // Why SetupWebUIDataSource: the Chromium default CSP with Trusted Types,
  // which Lit needs, and every generated file of resources/.
  // Why "::webui": inside eg::webui a bare "webui::" names this namespace.
  ::webui::SetupWebUIDataSource(source, kEgNewtabResources,
                                IDR_EG_NEWTAB_EG_NEWTAB_HTML);
  AddSharedResources(source);
  // Why narrower than Chromium's default img-src: tiles show favicons from
  // the local favicon database and avatars as data: URLs, nothing else.
  source->OverrideContentSecurityPolicy(
      network::mojom::CSPDirectiveName::ImgSrc,
      "img-src chrome://favicon2 chrome://resources data: 'self';");
  // Tile icons: chrome://favicon2/?size=24&scaleFactor=1x&pageUrl=<url>
  // &allowGoogleServerFallback=0, from the local favicon database only
  // (B6-D7: no network).
  content::URLDataSource::Add(
      profile,
      std::make_unique<FaviconSource>(profile,
                                      chrome::FaviconUrlFormat::kFavicon2));
}

EgNewTabUI::~EgNewTabUI() = default;

void EgNewTabUI::BindInterface(
    mojo::PendingReceiver<eg::mojom::NewTabPageHandlerFactory> receiver) {
  factory_receiver_.reset();
  factory_receiver_.Bind(std::move(receiver));
}

void EgNewTabUI::CreateNewTabPageHandler(
    mojo::PendingRemote<eg::mojom::NewTabPage> page,
    mojo::PendingReceiver<eg::mojom::NewTabPageHandler> handler) {
  Profile* profile = Profile::FromWebUI(web_ui())->GetOriginalProfile();
  handler_ = std::make_unique<EgNewTabPageHandler>(
      profile, g_browser_process->profile_manager(),
      g_browser_process->local_state(), web_ui()->GetWebContents(),
      std::move(page), std::move(handler));
}

WEB_UI_CONTROLLER_TYPE_IMPL(EgNewTabUI)

}  // namespace eg::webui
