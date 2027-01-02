// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_google_account_service_factory.h"

#include "base/files/file_path.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_service.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_selections.h"
#include "components/keyed_service/core/keyed_service.h"
#include "content/public/browser/browser_context.h"

namespace eg::google_account {

namespace {

// True for a temporary (ephemeral) profile whose attributes entry exists.
// A brand-new profile's entry may come after its services; the service then
// checks IsEphemeral() again before any request.
bool IsTemporaryProfile(const Profile* profile) {
  if (!g_browser_process || !g_browser_process->profile_manager()) {
    return false;
  }
  const ProfileAttributesEntry* const entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  return entry && entry->IsEphemeral();
}

}  // namespace

// static
EgGoogleAccountServiceFactory* EgGoogleAccountServiceFactory::GetInstance() {
  static base::NoDestructor<EgGoogleAccountServiceFactory> instance;
  return instance.get();
}

// static
EgGoogleAccountService* EgGoogleAccountServiceFactory::GetForProfile(
    Profile* profile) {
  if (!profile) {
    return nullptr;
  }
  return static_cast<EgGoogleAccountService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

EgGoogleAccountServiceFactory::EgGoogleAccountServiceFactory()
    : ProfileKeyedServiceFactory("EgGoogleAccountService",
                                 ProfileSelections::BuildForRegularProfile()) {}

EgGoogleAccountServiceFactory::~EgGoogleAccountServiceFactory() = default;

bool EgGoogleAccountServiceFactory::ServiceIsCreatedWithBrowserContext()
    const {
  // Why at profile start: the cookie listener must see the sign-in, and the
  // daily check runs at start.
  return true;
}

bool EgGoogleAccountServiceFactory::ServiceIsNULLWhileTesting() const {
  // Why: unit and browser tests have no Google cookies and must not reach
  // the network.
  return true;
}

std::unique_ptr<KeyedService>
EgGoogleAccountServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* const profile = Profile::FromBrowserContext(context);
  if (!profile || profile->IsGuestSession() || profile->IsSystemProfile() ||
      IsTemporaryProfile(profile)) {
    return nullptr;
  }
  return std::make_unique<EgGoogleAccountService>(profile);
}

}  // namespace eg::google_account
