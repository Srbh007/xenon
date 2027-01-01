// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-account (eg.mojom.AccountPageHandler,
// docs/architecture.md section 5.1): sign-in, recovery key, what syncs,
// devices (P4-14) and the offline .egbak backup (P4-15). One handler per
// open page. Account calls go through EgAccountBackend; while the server is
// not set up or not reachable they answer without touching the network.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_PAGE_HANDLER_H_

#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "build/build_config.h"
#include "chrome/browser/eg/webui/account/eg_account.mojom.h"
#include "chrome/browser/eg/webui/account/eg_account_backend.h"
#include "chrome/browser/eg/webui/account/eg_sync_server_probe.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/base/big_buffer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class Profile;

#if BUILDFLAG(IS_WIN)
class AuthenticatorWinInterface;
#endif

namespace eg::backup {
class EgBackupJob;
}  // namespace eg::backup

namespace eg::account {

class EgAccountPageHandler : public eg::mojom::AccountPageHandler,
                             public EgAccountBackend::Observer {
 public:
  EgAccountPageHandler(
      Profile* profile,
      mojo::PendingRemote<eg::mojom::AccountPage> page,
      mojo::PendingReceiver<eg::mojom::AccountPageHandler> receiver);
  EgAccountPageHandler(const EgAccountPageHandler&) = delete;
  EgAccountPageHandler& operator=(const EgAccountPageHandler&) = delete;
  ~EgAccountPageHandler() override;

  // Pure checks, unit tested.
  static bool IsKnownSyncType(const std::string& type);
  static eg::mojom::AccountResult ToMojo(AccountCallResult result);

  // eg::mojom::AccountPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void CheckServer(CheckServerCallback callback) override;
  void LogIn(const std::string& email,
             const std::string& passphrase,
             LogInCallback callback) override;
  void Register(const std::string& email,
                const std::string& invite,
                const std::string& passphrase,
                RegisterCallback callback) override;
  void Recover(const std::string& email,
               const std::string& recovery_key,
               const std::string& new_passphrase,
               RecoverCallback callback) override;
  void LogOut(LogOutCallback callback) override;
  void SetEnabledTypes(const std::vector<std::string>& types,
                       SetEnabledTypesCallback callback) override;
  void RevokeDevice(const std::string& device_id,
                    RevokeDeviceCallback callback) override;
  void BackUpNow(const std::string& passphrase,
                 BackUpNowCallback callback) override;
  void RestoreBackup(mojo_base::BigBuffer file,
                     const std::string& passphrase,
                     RestoreBackupCallback callback) override;

  // EgAccountBackend::Observer:
  void OnAccountStateChanged() override;

 private:
  // Builds the page data: server state from the last probe, sign-in state,
  // this profile's types, then (signed in and ready) the device list.
  void BuildPageData(
      base::OnceCallback<void(eg::mojom::AccountPageDataPtr)> callback);
  void OnServerChecked(
      base::OnceCallback<void(eg::mojom::AccountPageDataPtr)> callback,
      eg::mojom::SyncServerState state);
  void OnDevices(eg::mojom::AccountPageDataPtr data,
                 base::OnceCallback<void(eg::mojom::AccountPageDataPtr)>
                     callback,
                 AccountCallResult result,
                 std::vector<AccountDeviceInfo> devices);
  void PushPageData();
  // The backend if the server is usable, else the result to answer with.
  EgAccountBackend* UsableBackend(eg::mojom::AccountResult* why_not) const;

  // True while a backup or restore runs or Windows is asking.
  bool BackupBusy() const;
  // Asks Windows Hello / PIN where the PC has a sign-in method, then runs
  // `then` with the answer; runs it with true where it can't ask.
  void RunAfterWindowsSignIn(const std::u16string& message,
                             base::OnceCallback<void(bool)> then);
  void OnWindowsSignIn(base::OnceCallback<void(bool)> then,
                       bool authenticated);
  void OnReauthForBackup(std::string passphrase,
                         BackUpNowCallback callback,
                         bool authenticated);
  void OnReauthForRestore(std::vector<uint8_t> file,
                          std::string passphrase,
                          RestoreBackupCallback callback,
                          bool authenticated);
  void OnBackupDone(BackUpNowCallback callback,
                    eg::mojom::BackupResult result,
                    std::vector<uint8_t> file);
  void OnRestoreDone(RestoreBackupCallback callback,
                     eg::mojom::BackupResult result,
                     uint32_t profiles,
                     uint32_t passwords);

  // The profile that owns the page; outlives the WebUI and so this handler.
  raw_ptr<Profile> profile_;
  mojo::Remote<eg::mojom::AccountPage> page_;
  mojo::Receiver<eg::mojom::AccountPageHandler> receiver_;

  EgSyncServerProbe probe_;
  eg::mojom::SyncServerState server_state_ =
      eg::mojom::SyncServerState::kNotSetUp;
  PrefChangeRegistrar profile_prefs_;
  PrefChangeRegistrar local_prefs_;
  std::unique_ptr<eg::backup::EgBackupJob> backup_job_;
#if BUILDFLAG(IS_WIN)
  // Windows Hello / PIN check before a backup or a restore (DM14).
  std::unique_ptr<AuthenticatorWinInterface> authenticator_;
#endif
  base::ScopedObservation<EgAccountBackend, EgAccountBackend::Observer>
      backend_observation_{this};
  base::WeakPtrFactory<EgAccountPageHandler> weak_factory_{this};
};

}  // namespace eg::account

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_PAGE_HANDLER_H_
