// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-account (P4-14, P4-15): log in, recovery key, what syncs,
// devices, and the offline .egbak backup. The controller serves the page and
// hands it its AccountPageHandler (eg_account.mojom) through the factory.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_UI_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_UI_H_

#include <memory>

#include "chrome/browser/eg/webui/account/eg_account.mojom.h"
#include "content/public/browser/webui_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "ui/webui/mojo_web_ui_controller.h"

namespace content {
class WebUI;
}  // namespace content

namespace eg::account {
class EgAccountPageHandler;
}  // namespace eg::account

namespace eg::webui {

class EgAccountUI;

class EgAccountUIConfig : public content::DefaultWebUIConfig<EgAccountUI> {
 public:
  EgAccountUIConfig();
};

class EgAccountUI : public ui::MojoWebUIController,
                    public eg::mojom::AccountPageHandlerFactory {
 public:
  explicit EgAccountUI(content::WebUI* web_ui);
  EgAccountUI(const EgAccountUI&) = delete;
  EgAccountUI& operator=(const EgAccountUI&) = delete;
  ~EgAccountUI() override;

  // Called by the binder registered in PopulateWebUIFrameBinders().
  void BindInterface(
      mojo::PendingReceiver<eg::mojom::AccountPageHandlerFactory> receiver);

  // eg::mojom::AccountPageHandlerFactory:
  void CreateAccountPageHandler(
      mojo::PendingRemote<eg::mojom::AccountPage> page,
      mojo::PendingReceiver<eg::mojom::AccountPageHandler> handler) override;

 private:
  // Why reset on rebind: a reload makes a new page; the old pipe is gone.
  mojo::Receiver<eg::mojom::AccountPageHandlerFactory> factory_receiver_{
      this};
  std::unique_ptr<eg::account::EgAccountPageHandler> handler_;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_UI_H_
