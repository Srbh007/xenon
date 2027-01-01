// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields (P3-17): Shields on or off per site, blocked counts,
// filter lists and their last update. The config is added to the EG WebUI
// registry (lane 2, eg_webui_configs.cc) and the factory binder to
// Chromium's WebUI binders:
//   RegisterWebUIControllerInterfaceBinder<
//       eg::mojom::ShieldsPageHandlerFactory, eg::EgShieldsUI>(map);

#ifndef CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_UI_H_
#define CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_UI_H_

#include <memory>

#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/webui_config.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace content {
class WebUI;
}  // namespace content

namespace eg {

class EgShieldsPageHandler;
class EgShieldsUI;

inline constexpr char kEgShieldsHost[] = "eg-shields";

class EgShieldsUIConfig : public content::DefaultWebUIConfig<EgShieldsUI> {
 public:
  EgShieldsUIConfig()
      : DefaultWebUIConfig(content::kChromeUIScheme, kEgShieldsHost) {}
};

class EgShieldsUI : public ui::MojoWebUIController,
                   public mojom::ShieldsPageHandlerFactory {
 public:
  explicit EgShieldsUI(content::WebUI* web_ui);
  EgShieldsUI(const EgShieldsUI&) = delete;
  EgShieldsUI& operator=(const EgShieldsUI&) = delete;
  ~EgShieldsUI() override;

  void BindInterface(
      mojo::PendingReceiver<mojom::ShieldsPageHandlerFactory> receiver);

 private:
  // mojom::ShieldsPageHandlerFactory:
  void CreateShieldsPageHandler(
      mojo::PendingRemote<mojom::ShieldsPage> page,
      mojo::PendingReceiver<mojom::ShieldsPageHandler> handler) override;

  std::unique_ptr<EgShieldsPageHandler> page_handler_;
  mojo::Receiver<mojom::ShieldsPageHandlerFactory> factory_receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_UI_H_
