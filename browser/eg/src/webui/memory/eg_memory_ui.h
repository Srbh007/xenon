// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory (P3-17): memory per profile, sleeping tabs and "Free
// memory now". The config is added to the EG WebUI registry (lane 2,
// eg_webui_configs.cc) and the factory binder to Chromium's WebUI binders:
//   RegisterWebUIControllerInterfaceBinder<
//       eg::mojom::MemoryPageHandlerFactory, eg::EgMemoryUI>(map);

#ifndef CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_UI_H_
#define CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_UI_H_

#include <memory>

#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "content/public/browser/webui_config.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace content {
class BrowserContext;
class WebUI;
}  // namespace content

namespace eg {

class EgMemoryPageHandler;
class EgMemoryUI;

inline constexpr char kEgMemoryHost[] = "eg-memory";

class EgMemoryUIConfig : public content::DefaultWebUIConfig<EgMemoryUI> {
 public:
  EgMemoryUIConfig()
      : DefaultWebUIConfig(content::kChromeUIScheme, kEgMemoryHost) {}

  // Why on for every profile, incognito included: the RAM meter (P3-16)
  // opens this page from incognito windows too. The page shows the
  // original profiles' numbers either way.
  bool IsWebUIEnabled(content::BrowserContext* browser_context) override {
    return true;
  }
};

class EgMemoryUI : public ui::MojoWebUIController,
                   public mojom::MemoryPageHandlerFactory {
 public:
  explicit EgMemoryUI(content::WebUI* web_ui);
  EgMemoryUI(const EgMemoryUI&) = delete;
  EgMemoryUI& operator=(const EgMemoryUI&) = delete;
  ~EgMemoryUI() override;

  void BindInterface(
      mojo::PendingReceiver<mojom::MemoryPageHandlerFactory> receiver);

 private:
  // mojom::MemoryPageHandlerFactory:
  void CreateMemoryPageHandler(
      mojo::PendingRemote<mojom::MemoryPage> page,
      mojo::PendingReceiver<mojom::MemoryPageHandler> handler) override;

  std::unique_ptr<EgMemoryPageHandler> page_handler_;
  mojo::Receiver<mojom::MemoryPageHandlerFactory> factory_receiver_{this};

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_MEMORY_EG_MEMORY_UI_H_
