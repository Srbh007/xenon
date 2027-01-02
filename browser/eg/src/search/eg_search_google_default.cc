// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/search/eg_search_google_default.h"

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/choice_made_location.h"
#include "components/search_engines/default_search_manager.h"
#include "components/search_engines/search_engines_pref_names.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"

namespace eg::search {

namespace {

// Runs the move on a loaded service. Sets eg.search.google_default_done unless
// the move has to be tried again at the next launch (the default is controlled
// by policy or an extension, or the new default was not saved because the
// keywords database failed to load).
void RunMigration(TemplateURLService& service, PrefService& prefs) {
  if (prefs.GetBoolean(pref_names::kSearchGoogleDefaultDone)) {
    return;
  }

  // The DefaultSearchManager reads the saved default from prefs: FROM_USER is
  // a stored default_search_provider.template_url_data, FROM_FALLBACK the
  // prepopulated fallback (Google after search/google-default.patch).
  DefaultSearchManager* manager = service.GetDefaultSearchManager();
  DefaultSearchManager::Source source = DefaultSearchManager::FROM_FALLBACK;
  const TemplateURLData* current = manager->GetDefaultSearchEngine(&source);
  if (source != DefaultSearchManager::FROM_USER &&
      source != DefaultSearchManager::FROM_FALLBACK) {
    return;
  }

  const bool user_chose =
      prefs.GetInt64(
          ::prefs::kDefaultSearchProviderChoiceScreenCompletionTimestamp) != 0;
  const bool choice_screen_done =
      !prefs
           .GetString(
               ::prefs::kDefaultSearchProviderChoiceScreenCompletionVersion)
           .empty();
  if (ShouldSwitchToGoogle(current ? current->prepopulate_id : 0, user_chose,
                           choice_screen_done)) {
    // Why set Google rather than clear the stored default (which would follow
    // the Google fallback): clearing default_search_provider_data makes 159's
    // kResetTamperedDefaultSearchEngine (on by default) set
    // kUnacknowledgedDefaultSearchEngineResetOccurred, a "search engine was
    // reset" notice. kOther: not a user choice, so no choice record is
    // written and the user can still pick any engine later.
    service.SetUserSelectedDefaultSearchProviderByPrepopulateId(
        kGooglePrepopulateId, ::search_engines::ChoiceMadeLocation::kOther);
    const TemplateURLData* now = manager->GetDefaultSearchEngine(nullptr);
    if (!now || now->prepopulate_id != kGooglePrepopulateId) {
      return;
    }
  }
  prefs.SetBoolean(pref_names::kSearchGoogleDefaultDone, true);
}

// Waits for one profile's TemplateURLService to load, runs the move and
// deletes itself; also deletes itself if the service shuts down first.
class GoogleDefaultMigrator : public TemplateURLServiceObserver {
 public:
  GoogleDefaultMigrator(TemplateURLService* service, PrefService* prefs);
  GoogleDefaultMigrator(const GoogleDefaultMigrator&) = delete;
  GoogleDefaultMigrator& operator=(const GoogleDefaultMigrator&) = delete;
  ~GoogleDefaultMigrator() override;

  // TemplateURLServiceObserver:
  void OnTemplateURLServiceChanged() override;
  void OnTemplateURLServiceShuttingDown() override;

 private:
  void OnLoaded();

  raw_ptr<TemplateURLService> service_;
  raw_ptr<PrefService> prefs_;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      observation_{this};
  base::CallbackListSubscription loaded_subscription_;
};

GoogleDefaultMigrator::GoogleDefaultMigrator(TemplateURLService* service,
                                             PrefService* prefs)
    : service_(service), prefs_(prefs) {
  observation_.Observe(service);
  loaded_subscription_ = service->RegisterOnLoadedCallback(base::BindOnce(
      &GoogleDefaultMigrator::OnLoaded, base::Unretained(this)));
}

GoogleDefaultMigrator::~GoogleDefaultMigrator() = default;

void GoogleDefaultMigrator::OnTemplateURLServiceChanged() {}

void GoogleDefaultMigrator::OnTemplateURLServiceShuttingDown() {
  delete this;
}

void GoogleDefaultMigrator::OnLoaded() {
  RunMigration(*service_, *prefs_);
  // Destroying the subscription inside its own notification is supported
  // (base/callback_list.h).
  delete this;
}

}  // namespace

std::optional<int> PrepopulateIdForEngine(std::string_view engine_id) {
  if (engine_id == "google") {
    return kGooglePrepopulateId;
  }
  if (engine_id == "bing") {
    return kBingPrepopulateId;
  }
  if (engine_id == "duckduckgo") {
    return kDuckDuckGoPrepopulateId;
  }
  return std::nullopt;
}

bool ShouldSwitchToGoogle(int current_prepopulate_id,
                          bool user_chose,
                          bool choice_screen_done) {
  return current_prepopulate_id == kDuckDuckGoPrepopulateId && !user_chose &&
         !choice_screen_done;
}

void MaybeMakeGoogleDefault(TemplateURLService* service,
                            PrefService* profile_prefs) {
  if (!service || !profile_prefs ||
      profile_prefs->GetBoolean(pref_names::kSearchGoogleDefaultDone)) {
    return;
  }
  if (service->loaded()) {
    RunMigration(*service, *profile_prefs);
    return;
  }
  // Owns itself until the service loads or shuts down.
  new GoogleDefaultMigrator(service, profile_prefs);
}

}  // namespace eg::search
