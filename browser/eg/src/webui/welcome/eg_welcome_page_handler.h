// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-welcome (P2-15, eg.mojom.WelcomePageHandler):
// lists Chrome profiles, runs "Import from Chrome" through WelcomeImporter,
// and marks the first-run page done.

#ifndef CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_

#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "chrome/browser/eg/webui/welcome/eg_welcome_importer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

namespace eg::welcome {

class EgWelcomePageHandler : public eg::mojom::WelcomePageHandler {
 public:
  EgWelcomePageHandler(
      mojo::PendingReceiver<eg::mojom::WelcomePageHandler> receiver,
      mojo::PendingRemote<eg::mojom::WelcomePage> page,
      Profile* profile,
      std::unique_ptr<WelcomeImporter> importer);

  EgWelcomePageHandler(const EgWelcomePageHandler&) = delete;
  EgWelcomePageHandler& operator=(const EgWelcomePageHandler&) = delete;

  ~EgWelcomePageHandler() override;

  // eg::mojom::WelcomePageHandler:
  void GetChromeProfiles(GetChromeProfilesCallback callback) override;
  void ImportChromeProfiles(const std::vector<std::string>& source_ids) override;
  void FinishWelcome() override;

 private:
  void OnSources(GetChromeProfilesCallback callback,
                 std::vector<ChromeSource> sources);
  void OnProgress(const std::string& source_id, uint8_t percent);
  void OnFinished(const std::string& source_id, bool success);

  mojo::Receiver<eg::mojom::WelcomePageHandler> receiver_;
  mojo::Remote<eg::mojom::WelcomePage> page_;
  const raw_ptr<Profile> profile_;
  std::unique_ptr<WelcomeImporter> importer_;
  base::WeakPtrFactory<EgWelcomePageHandler> weak_factory_{this};
};

}  // namespace eg::welcome

#endif  // CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_PAGE_HANDLER_H_
