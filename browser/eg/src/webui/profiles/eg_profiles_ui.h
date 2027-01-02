// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-profiles (P2-14): every Xenon profile with search, groups and
// the link-rule editor. The controller serves the page and hands the page
// its ProfilesPageHandler (eg_pages.mojom) through the factory.

#ifndef CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_UI_H_
#define CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_UI_H_

#include <memory>

#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace content {
class BrowserContext;
class WebUI;
}  // namespace content

namespace eg::webui {

class EgProfilesPageHandler;
class EgProfilesUI;

class EgProfilesUIConfig : public content::DefaultWebUIConfig<EgProfilesUI> {
 public:
  EgProfilesUIConfig();

  // content::WebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

class EgProfilesUI : public ui::MojoWebUIController,
                     public eg::mojom::ProfilesPageHandlerFactory {
 public:
  explicit EgProfilesUI(content::WebUI* web_ui);
  EgProfilesUI(const EgProfilesUI&) = delete;
  EgProfilesUI& operator=(const EgProfilesUI&) = delete;
  ~EgProfilesUI() override;

  // Called by the binder registered in PopulateWebUIFrameBinders().
  void BindInterface(
      mojo::PendingReceiver<eg::mojom::ProfilesPageHandlerFactory> receiver);

  // eg::mojom::ProfilesPageHandlerFactory:
  void CreateProfilesPageHandler(
      mojo::PendingRemote<eg::mojom::ProfilesPage> page,
      mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> handler) override;

 private:
  // Why reset on rebind: a reload makes a new page; the old pipe is gone.
  mojo::Receiver<eg::mojom::ProfilesPageHandlerFactory> factory_receiver_{
      this};
  std::unique_ptr<EgProfilesPageHandler> handler_;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_UI_H_
