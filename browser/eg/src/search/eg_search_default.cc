// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/search/eg_search_default.h"

#include <optional>

#include "chrome/browser/eg/search/eg_search_google_default.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/search_engines/choice_made_location.h"
#include "components/search_engines/template_url_service.h"

namespace eg::search {

void SetDefaultEngine(Profile* profile, std::string_view engine_id) {
  const std::optional<int> prepopulate_id = PrepopulateIdForEngine(engine_id);
  if (!profile || !prepopulate_id) {
    return;
  }
  // The factory redirects incognito and guest to their original profile.
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  if (!service || !service->CanDefaultSearchProviderBeModifiedByUser()) {
    return;
  }
  // Reuses the profile's existing entry for the engine (keeping user edits),
  // or adds it from the prepopulated list. kSearchSettings: the user picked
  // it, so 159 records the choice as it does for chrome://settings/search.
  service->SetUserSelectedDefaultSearchProviderByPrepopulateId(
      *prepopulate_id, ::search_engines::ChoiceMadeLocation::kSearchSettings);
}

}  // namespace eg::search
