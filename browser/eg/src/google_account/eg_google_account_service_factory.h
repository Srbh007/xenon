// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_FACTORY_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_FACTORY_H_

#include <memory>

#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"

class KeyedService;
class Profile;

namespace content {
class BrowserContext;
}  // namespace content

namespace eg::google_account {

class EgGoogleAccountService;

// Makes one EgGoogleAccountService per regular profile, with the profile
// (B6-D10). None for incognito, guest, system and temporary profiles.
class EgGoogleAccountServiceFactory : public ProfileKeyedServiceFactory {
 public:
  static EgGoogleAccountServiceFactory* GetInstance();
  static EgGoogleAccountService* GetForProfile(Profile* profile);

  EgGoogleAccountServiceFactory(const EgGoogleAccountServiceFactory&) =
      delete;
  EgGoogleAccountServiceFactory& operator=(
      const EgGoogleAccountServiceFactory&) = delete;

 private:
  friend class base::NoDestructor<EgGoogleAccountServiceFactory>;

  EgGoogleAccountServiceFactory();
  ~EgGoogleAccountServiceFactory() override;

  // BrowserContextKeyedServiceFactory:
  bool ServiceIsCreatedWithBrowserContext() const override;
  bool ServiceIsNULLWhileTesting() const override;
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_FACTORY_H_
