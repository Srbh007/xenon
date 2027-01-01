// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Connects chrome://eg-account (lane 16, eg::account::EgAccountBackend) to
// EgAccountService (P4-11). Why an adapter: the page's interface has no
// browser deps, and the service keeps its own richer Result and Error types
// for the provider hosts.

#ifndef CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_BACKEND_ADAPTER_H_
#define CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_BACKEND_ADAPTER_H_

#include <string>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "chrome/browser/eg/sync/eg_account_service.h"
#include "chrome/browser/eg/webui/account/eg_account_backend.h"

namespace eg::sync {

class EgAccountBackendAdapter final : public account::EgAccountBackend,
                                      public EgAccountService::Observer {
 public:
  // Creates the one adapter for `service` and registers it with
  // EgAccountBackend::SetInstance(). Called once, by EgAccountService::Get().
  static void CreateFor(EgAccountService& service);

  explicit EgAccountBackendAdapter(EgAccountService& service);
  EgAccountBackendAdapter(const EgAccountBackendAdapter&) = delete;
  EgAccountBackendAdapter& operator=(const EgAccountBackendAdapter&) = delete;
  ~EgAccountBackendAdapter() override;

  static account::AccountCallResult ToCallResult(EgAccountService::Error error);

  // account::EgAccountBackend:
  bool IsSignedIn() const override;
  std::string GetEmail() const override;
  void LogIn(const std::string& email,
             const std::string& passphrase,
             ResultCallback callback) override;
  void Register(const std::string& email,
                const std::string& invite,
                const std::string& passphrase,
                RegisterCallback callback) override;
  void Recover(const std::string& email,
               const std::string& recovery_key,
               const std::string& new_passphrase,
               ResultCallback callback) override;
  void LogOut(base::OnceClosure callback) override;
  void GetDevices(DevicesCallback callback) override;
  void RevokeDevice(const std::string& device_id,
                    ResultCallback callback) override;
  void AddObserver(account::EgAccountBackend::Observer* observer) override;
  void RemoveObserver(account::EgAccountBackend::Observer* observer) override;

 private:
  // EgAccountService::Observer:
  void OnAccountChanged() override;

  const raw_ref<EgAccountService> service_;
  base::ObserverList<account::EgAccountBackend::Observer>::Unchecked
      observers_;
  base::ScopedObservation<EgAccountService, EgAccountService::Observer>
      observation_{this};
};

}  // namespace eg::sync

#endif  // CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_BACKEND_ADAPTER_H_
