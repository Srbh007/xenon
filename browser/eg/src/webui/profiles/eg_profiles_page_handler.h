// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-profiles (eg.mojom.ProfilesPageHandler,
// docs/architecture.md section 5.1). One handler per open page.

#ifndef CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_

#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

namespace eg::webui {

class EgProfilesPageHandler : public eg::mojom::ProfilesPageHandler {
 public:
  EgProfilesPageHandler(
      Profile* profile,
      mojo::PendingRemote<eg::mojom::ProfilesPage> page,
      mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> receiver);
  EgProfilesPageHandler(const EgProfilesPageHandler&) = delete;
  EgProfilesPageHandler& operator=(const EgProfilesPageHandler&) = delete;
  ~EgProfilesPageHandler() override;

  // eg::mojom::ProfilesPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void OpenProfile(const std::string& eg_profile_id) override;
  void UpdateProfile(eg::mojom::ProfileInfoPtr info,
                     UpdateProfileCallback callback) override;
  void SetLinkRules(std::vector<eg::mojom::LinkRulePtr> rules,
                    SetLinkRulesCallback callback) override;

 private:
  // The profile that owns the page; outlives the WebUI and so this handler.
  raw_ptr<Profile> profile_;
  mojo::Remote<eg::mojom::ProfilesPage> page_;
  mojo::Receiver<eg::mojom::ProfilesPageHandler> receiver_;
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_
