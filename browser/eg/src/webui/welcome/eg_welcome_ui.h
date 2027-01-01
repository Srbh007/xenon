// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-welcome, Xenon's first-run page (P2-15, architecture 5.1). It
// replaces Helium's chrome://setup as the page the first start opens. Main
// action: "Import from Chrome". Registered through the EG WebUI registry
// (chrome/browser/eg/webui/eg_webui_configs.cc).

#ifndef CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_UI_H_
#define CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_UI_H_

#include <memory>

#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/webui_config.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace eg::welcome {
class EgWelcomePageHandler;
}  // namespace eg::welcome

class EgWelcomeUI;

// Why the literal: it is eg::webui::kWelcomeHost (eg_webui_hosts.h); the
// static_assert in the .cc keeps the two equal.
inline constexpr char kEgWelcomeHost[] = "eg-welcome";

class EgWelcomeUIConfig : public content::DefaultWebUIConfig<EgWelcomeUI> {
 public:
  EgWelcomeUIConfig()
      : DefaultWebUIConfig(content::kChromeUIScheme, kEgWelcomeHost) {}
};

class EgWelcomeUI : public ui::MojoWebUIController,
                    public eg::mojom::WelcomePageHandlerFactory {
 public:
  explicit EgWelcomeUI(content::WebUI* web_ui);

  EgWelcomeUI(const EgWelcomeUI&) = delete;
  EgWelcomeUI& operator=(const EgWelcomeUI&) = delete;

  ~EgWelcomeUI() override;

  // Binds the page's factory; called through the EG WebUI registry.
  void BindInterface(
      mojo::PendingReceiver<eg::mojom::WelcomePageHandlerFactory> receiver);

 private:
  // eg::mojom::WelcomePageHandlerFactory:
  void CreateWelcomePageHandler(
      mojo::PendingRemote<eg::mojom::WelcomePage> page,
      mojo::PendingReceiver<eg::mojom::WelcomePageHandler> handler) override;

  std::unique_ptr<eg::welcome::EgWelcomePageHandler> handler_;
  mojo::Receiver<eg::mojom::WelcomePageHandlerFactory> factory_receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

#endif  // CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_UI_H_
