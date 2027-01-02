// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-newtab (B6-D6, R1): Xenon's new tab page for regular
// profiles. The controller serves the page and its favicons and hands the
// page its NewTabPageHandler (eg_pages.mojom) through the factory.

#ifndef CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_UI_H_
#define CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_UI_H_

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

class EgNewTabPageHandler;
class EgNewTabUI;

class EgNewTabUIConfig : public content::DefaultWebUIConfig<EgNewTabUI> {
 public:
  EgNewTabUIConfig();

  // content::WebUIConfig:
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override;
};

class EgNewTabUI : public ui::MojoWebUIController,
                   public eg::mojom::NewTabPageHandlerFactory {
 public:
  explicit EgNewTabUI(content::WebUI* web_ui);
  EgNewTabUI(const EgNewTabUI&) = delete;
  EgNewTabUI& operator=(const EgNewTabUI&) = delete;
  ~EgNewTabUI() override;

  // Called by the binder registered in PopulateWebUIFrameBinders().
  void BindInterface(
      mojo::PendingReceiver<eg::mojom::NewTabPageHandlerFactory> receiver);

  // eg::mojom::NewTabPageHandlerFactory:
  void CreateNewTabPageHandler(
      mojo::PendingRemote<eg::mojom::NewTabPage> page,
      mojo::PendingReceiver<eg::mojom::NewTabPageHandler> handler) override;

 private:
  // Why reset on rebind: a reload makes a new page; the old pipe is gone.
  mojo::Receiver<eg::mojom::NewTabPageHandlerFactory> factory_receiver_{this};
  std::unique_ptr<EgNewTabPageHandler> handler_;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_UI_H_
