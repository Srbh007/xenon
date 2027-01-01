// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon sync provider host (P4-12, decision D13): Helium's private sync runs
// unchanged in every profile, and this per-profile host is its provider
// (Kind::kEgNative) instead of an extension. It stores the profile's vault on
// eg-sync through the browser-wide EgAccountService, and only ever the vault
// whose uuid is the profile's eg_profile_id. It also drives the coordinator's
// setup by itself once the account is logged in, so one login starts sync in
// every profile with no per-profile steps.

#ifndef CHROME_BROWSER_EG_SYNC_EG_SYNC_PROVIDER_HOST_H_
#define CHROME_BROWSER_EG_SYNC_EG_SYNC_PROVIDER_HOST_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/eg/sync/eg_account_service.h"
#include "chrome/browser/sync/private_sync/private_sync.mojom.h"
#include "chrome/browser/sync/private_sync/private_sync_provider_host.h"
#include "components/keyed_service/core/keyed_service.h"
#include "mojo/public/cpp/bindings/receiver.h"

class Profile;
class ProfileKeyedServiceFactory;

namespace eg::sync {

// The provider id stored in helium.private_sync.configuration.
inline constexpr char kEgProviderId[] = "xenon-account";

class EgSyncProviderHost : public KeyedService,
                           public browser_sync::PrivateSyncProviderHost,
                           public browser_sync::mojom::PrivateSyncPage,
                           public EgAccountService::Observer {
 public:
  // Null for profiles without one (system profile).
  static EgSyncProviderHost* GetForProfile(Profile* profile);
  static ProfileKeyedServiceFactory* GetFactory();

  explicit EgSyncProviderHost(Profile* profile);
  EgSyncProviderHost(const EgSyncProviderHost&) = delete;
  EgSyncProviderHost& operator=(const EgSyncProviderHost&) = delete;
  ~EgSyncProviderHost() override;

  // Called by the profile's PrivateSyncCoordinator right after it is made
  // with this host. The host watches its status (as a page would) and calls
  // its setup steps.
  void AttachCoordinator(browser_sync::mojom::PrivateSyncHandler* coordinator);

  // The vault this profile may use: its eg_profile_id.
  std::string VaultUuid() const;

  // browser_sync::PrivateSyncProviderHost:
  std::vector<Provider> GetProviders() const override;
  std::optional<State> GetProviderState(
      const std::string& provider_id) const override;
  void Configure(const std::string& provider_id,
                 ResponseCallback callback) override;
  void ListVaults(const std::string& provider_id,
                  ResponseCallback callback) override;
  void CreateVault(const std::string& provider_id,
                   const std::string& vault_uuid,
                   const std::string& name,
                   ResponseCallback callback) override;
  void ReadObject(const std::string& provider_id,
                  const std::string& vault_uuid,
                  const std::string& object_id,
                  size_t max_bytes,
                  ResponseCallback callback) override;
  void WriteObject(const std::string& provider_id,
                   const std::string& vault_uuid,
                   const std::string& object_id,
                   std::vector<uint8_t> data,
                   std::optional<std::string> expected_revision,
                   std::optional<uint32_t> retention_epoch,
                   ResponseCallback callback) override;
  void CollectEpochs(const std::string& provider_id,
                     const std::string& vault_uuid,
                     uint32_t minimum_retained_epoch,
                     ResponseCallback callback) override;
  void WrapKey(const std::string& provider_id,
               const std::string& vault_uuid,
               std::vector<uint8_t> vault_key,
               ResponseCallback callback) override;
  void UnwrapKey(const std::string& provider_id,
                 const std::string& vault_uuid,
                 std::vector<uint8_t> key_envelope,
                 ResponseCallback callback) override;
  void CancelRequests(const std::string& provider_id) override;
  void AddObserver(PrivateSyncProviderHost::Observer* observer) override;
  void RemoveObserver(PrivateSyncProviderHost::Observer* observer) override;
  base::WeakPtr<PrivateSyncProviderHost> GetWeakPtr() override;

  // KeyedService:
  void Shutdown() override;

 private:
  // browser_sync::mojom::PrivateSyncPage:
  void StatusChanged(browser_sync::mojom::PrivateSyncStatusPtr status) override;

  // EgAccountService::Observer:
  void OnAccountChanged() override;

  // Checks the request is ours (provider id, own vault, logged in). On
  // failure answers `callback` and returns false.
  bool Check(const std::string& provider_id,
             const std::string* vault_uuid,
             ResponseCallback& callback);
  // Keeps `callback` until Answer() or CancelRequests().
  uint64_t Track(ResponseCallback callback);
  // Answers a tracked request (always posted, never re-entrant).
  void Answer(uint64_t id, Response response);
  void Fail(ResponseCallback callback, Error error);
  void Send(EgAccountService::VaultRequest request,
            base::OnceCallback<Response(EgAccountService::HttpResponse)> parse,
            ResponseCallback callback);
  void OnHttp(uint64_t id,
              base::OnceCallback<Response(EgAccountService::HttpResponse)> parse,
              EgAccountService::HttpResponse response);
  Failure FailureFor(const EgAccountService::HttpResponse& response);
  void SetOffline(bool offline);
  void NotifyProvidersChanged();

  // Auto setup.
  void BindCoordinator();
  void MaybeSetUp(bool retrying);
  void OnSetupError();

  const raw_ptr<Profile> profile_;
  const raw_ptr<EgAccountService> account_;
  raw_ptr<browser_sync::mojom::PrivateSyncHandler> coordinator_ = nullptr;
  mojo::Receiver<browser_sync::mojom::PrivateSyncPage> page_receiver_{this};
  browser_sync::mojom::PrivateSyncStatusPtr last_status_;

  uint64_t next_request_id_ = 0;
  std::map<uint64_t, ResponseCallback> requests_;
  bool offline_ = false;
  bool quota_exceeded_ = false;

  // Auto setup runs once per login; a user who disconnects on the private
  // sync page is left alone until the next login.
  bool setup_done_ = false;
  bool gave_up_ = false;
  int setup_failures_ = 0;
  bool was_signed_in_ = false;
  base::OneShotTimer retry_timer_;

  base::ObserverList<PrivateSyncProviderHost::Observer> observers_;
  base::ScopedObservation<EgAccountService, EgAccountService::Observer>
      account_observation_{this};
  base::WeakPtrFactory<EgSyncProviderHost> weak_ptr_factory_{this};
};

}  // namespace eg::sync

#endif  // CHROME_BROWSER_EG_SYNC_EG_SYNC_PROVIDER_HOST_H_
