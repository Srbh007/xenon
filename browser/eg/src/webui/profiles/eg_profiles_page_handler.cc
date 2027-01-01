// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/profiles/eg_profiles_page_handler.h"

#include <utility>

namespace eg::webui {

// Scaffold (build 5 lane 2 job A): the Mojo wiring every EG page copies.
// P2-14 (p5/profiles-page) fills in the data, the actions and the events.
EgProfilesPageHandler::EgProfilesPageHandler(
    Profile* profile,
    mojo::PendingRemote<eg::mojom::ProfilesPage> page,
    mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> receiver)
    : profile_(profile),
      page_(std::move(page)),
      receiver_(this, std::move(receiver)) {}

EgProfilesPageHandler::~EgProfilesPageHandler() = default;

void EgProfilesPageHandler::GetPageData(GetPageDataCallback callback) {
  std::move(callback).Run(eg::mojom::ProfilesPageData::New());
}

void EgProfilesPageHandler::OpenProfile(const std::string& eg_profile_id) {}

void EgProfilesPageHandler::UpdateProfile(eg::mojom::ProfileInfoPtr info,
                                          UpdateProfileCallback callback) {
  std::move(callback).Run(false);
}

void EgProfilesPageHandler::SetLinkRules(
    std::vector<eg::mojom::LinkRulePtr> rules,
    SetLinkRulesCallback callback) {
  std::move(callback).Run(false);
}

}  // namespace eg::webui
