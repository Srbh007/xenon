// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/eg_account_page_handler.h"

#include <algorithm>
#include <initializer_list>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/account/eg_backup_job.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/device_reauth/win/authenticator_win.h"
#endif

namespace eg::account {

namespace {

using eg::mojom::AccountResult;
using eg::mojom::BackupResult;
using eg::mojom::SyncServerState;

constexpr std::string_view kKnownSyncTypes[] = {
    eg::pref_names::kSyncTypePasswords,
    eg::pref_names::kSyncTypeBookmarks,
    eg::pref_names::kSyncTypeSettings,
    eg::pref_names::kSyncTypeLinkRules,
};

// Why caps: the page is trusted, but a broken renderer must not make the
// browser hash megabytes of "passphrase".
constexpr size_t kMaxFieldChars = 1024;

bool FieldsOk(std::initializer_list<const std::string*> fields) {
  return std::ranges::all_of(fields, [](const std::string* f) {
    return !f->empty() && f->size() <= kMaxFieldChars;
  });
}

// Wipes a copy of a secret once it's no longer needed.
void Wipe(std::string& secret) {
  std::fill(secret.begin(), secret.end(), '\0');
  secret.clear();
}

}  // namespace

EgAccountPageHandler::EgAccountPageHandler(
    Profile* profile,
    mojo::PendingRemote<eg::mojom::AccountPage> page,
    mojo::PendingReceiver<eg::mojom::AccountPageHandler> receiver)
    : profile_(profile),
      page_(std::move(page)),
      receiver_(this, std::move(receiver)) {
  // Why prefs observers: the synced types can change in another window of
  // this profile, the server URL in any profile (rule W2: events).
  profile_prefs_.Init(profile_->GetPrefs());
  profile_prefs_.Add(eg::pref_names::kSyncEnabledTypes,
                     base::BindRepeating(&EgAccountPageHandler::PushPageData,
                                         base::Unretained(this)));
  local_prefs_.Init(g_browser_process->local_state());
  local_prefs_.Add(eg::pref_names::kSyncServerUrl,
                   base::BindRepeating(&EgAccountPageHandler::PushPageData,
                                       base::Unretained(this)));
  if (EgAccountBackend* backend = EgAccountBackend::GetInstance()) {
    backend_observation_.Observe(backend);
  }
}

EgAccountPageHandler::~EgAccountPageHandler() = default;

// static
bool EgAccountPageHandler::IsKnownSyncType(const std::string& type) {
  return std::ranges::find(kKnownSyncTypes, type) !=
         std::ranges::end(kKnownSyncTypes);
}

// static
AccountResult EgAccountPageHandler::ToMojo(AccountCallResult result) {
  switch (result) {
    case AccountCallResult::kOk:
      return AccountResult::kOk;
    case AccountCallResult::kServerNotSetUp:
      return AccountResult::kServerNotSetUp;
    case AccountCallResult::kUnreachable:
      return AccountResult::kUnreachable;
    case AccountCallResult::kWrongCredentials:
      return AccountResult::kWrongCredentials;
    case AccountCallResult::kRateLimited:
      return AccountResult::kRateLimited;
    case AccountCallResult::kBadInvite:
      return AccountResult::kBadInvite;
    case AccountCallResult::kFailed:
      return AccountResult::kFailed;
  }
  return AccountResult::kFailed;
}

// ---- Page data -------------------------------------------------------------

void EgAccountPageHandler::GetPageData(GetPageDataCallback callback) {
  BuildPageData(std::move(callback));
}

void EgAccountPageHandler::CheckServer(CheckServerCallback callback) {
  probe_.Check(base::BindOnce(
      [](base::WeakPtr<EgAccountPageHandler> self,
         CheckServerCallback callback, SyncServerState state) {
        if (self) {
          const bool changed = self->server_state_ != state;
          self->server_state_ = state;
          if (changed) {
            self->PushPageData();
          }
        }
        std::move(callback).Run(state);
      },
      weak_factory_.GetWeakPtr(), std::move(callback)));
}

void EgAccountPageHandler::BuildPageData(
    base::OnceCallback<void(eg::mojom::AccountPageDataPtr)> callback) {
  // Why probe on every build: "not reachable" must clear by itself once the
  // server is back, and a build happens only on load or on an event.
  probe_.Check(base::BindOnce(&EgAccountPageHandler::OnServerChecked,
                              weak_factory_.GetWeakPtr(),
                              std::move(callback)));
}

void EgAccountPageHandler::OnServerChecked(
    base::OnceCallback<void(eg::mojom::AccountPageDataPtr)> callback,
    SyncServerState state) {
  server_state_ = state;
  auto data = eg::mojom::AccountPageData::New();
  data->server_state = state;
  if (state != SyncServerState::kNotSetUp) {
    data->server_origin =
        GetConfiguredServerOrigin(*g_browser_process->local_state()).spec();
  }
  for (const base::Value& type :
       profile_->GetPrefs()->GetList(eg::pref_names::kSyncEnabledTypes)) {
    if (type.is_string() && IsKnownSyncType(type.GetString())) {
      data->enabled_types.push_back(type.GetString());
    }
  }
  EgAccountBackend* backend = EgAccountBackend::GetInstance();
  if (backend && backend->IsSignedIn()) {
    data->signed_in = true;
    data->email = backend->GetEmail();
  }
  if (!data->signed_in || state != SyncServerState::kReady) {
    std::move(callback).Run(std::move(data));
    return;
  }
  backend->GetDevices(base::BindOnce(&EgAccountPageHandler::OnDevices,
                                     weak_factory_.GetWeakPtr(),
                                     std::move(data), std::move(callback)));
}

void EgAccountPageHandler::OnDevices(
    eg::mojom::AccountPageDataPtr data,
    base::OnceCallback<void(eg::mojom::AccountPageDataPtr)> callback,
    AccountCallResult result,
    std::vector<AccountDeviceInfo> devices) {
  if (result == AccountCallResult::kOk) {
    for (const AccountDeviceInfo& d : devices) {
      data->devices.push_back(eg::mojom::AccountDevice::New(
          d.id, d.name, d.platform, d.last_seen, d.current));
    }
  } else {
    LOG(WARNING) << "eg-account: device list failed ("
                 << static_cast<int>(result) << ")";
  }
  std::move(callback).Run(std::move(data));
}

void EgAccountPageHandler::PushPageData() {
  BuildPageData(base::BindOnce(
      [](base::WeakPtr<EgAccountPageHandler> self,
         eg::mojom::AccountPageDataPtr data) {
        if (self) {
          self->page_->OnPageDataChanged(std::move(data));
        }
      },
      weak_factory_.GetWeakPtr()));
}

void EgAccountPageHandler::OnAccountStateChanged() {
  PushPageData();
}

EgAccountBackend* EgAccountPageHandler::UsableBackend(
    AccountResult* why_not) const {
  if (server_state_ == SyncServerState::kNotSetUp) {
    *why_not = AccountResult::kServerNotSetUp;
    return nullptr;
  }
  if (server_state_ == SyncServerState::kUnreachable) {
    *why_not = AccountResult::kUnreachable;
    return nullptr;
  }
  EgAccountBackend* backend = EgAccountBackend::GetInstance();
  if (!backend) {
    *why_not = AccountResult::kNotAvailable;
  }
  return backend;
}

// ---- Account ---------------------------------------------------------------

void EgAccountPageHandler::LogIn(const std::string& email,
                                 const std::string& passphrase,
                                 LogInCallback callback) {
  AccountResult why_not = AccountResult::kFailed;
  EgAccountBackend* backend = UsableBackend(&why_not);
  if (!backend || !FieldsOk({&email, &passphrase})) {
    std::move(callback).Run(backend ? AccountResult::kFailed : why_not);
    return;
  }
  backend->LogIn(email, passphrase,
                 base::BindOnce(&EgAccountPageHandler::ToMojo)
                     .Then(std::move(callback)));
}

void EgAccountPageHandler::Register(const std::string& email,
                                    const std::string& invite,
                                    const std::string& passphrase,
                                    RegisterCallback callback) {
  AccountResult why_not = AccountResult::kFailed;
  EgAccountBackend* backend = UsableBackend(&why_not);
  if (!backend || !FieldsOk({&email, &invite, &passphrase})) {
    std::move(callback).Run(backend ? AccountResult::kFailed : why_not, {});
    return;
  }
  backend->Register(
      email, invite, passphrase,
      base::BindOnce(
          [](RegisterCallback callback, AccountCallResult result,
             std::vector<std::string> words) {
            // Why: the words are only ever shown after a real sign-up.
            if (result != AccountCallResult::kOk) {
              words.clear();
            }
            std::move(callback).Run(ToMojo(result), words);
          },
          std::move(callback)));
}

void EgAccountPageHandler::Recover(const std::string& email,
                                   const std::string& recovery_key,
                                   const std::string& new_passphrase,
                                   RecoverCallback callback) {
  AccountResult why_not = AccountResult::kFailed;
  EgAccountBackend* backend = UsableBackend(&why_not);
  if (!backend || !FieldsOk({&email, &recovery_key, &new_passphrase})) {
    std::move(callback).Run(backend ? AccountResult::kFailed : why_not);
    return;
  }
  backend->Recover(email, recovery_key, new_passphrase,
                   base::BindOnce(&EgAccountPageHandler::ToMojo)
                       .Then(std::move(callback)));
}

void EgAccountPageHandler::LogOut(LogOutCallback callback) {
  // Why no server check: signing out only forgets local keys and tokens.
  EgAccountBackend* backend = EgAccountBackend::GetInstance();
  if (!backend) {
    std::move(callback).Run();
    return;
  }
  backend->LogOut(std::move(callback));
}

void EgAccountPageHandler::SetEnabledTypes(
    const std::vector<std::string>& types,
    SetEnabledTypesCallback callback) {
  base::ListValue list;
  std::set<std::string> seen;
  for (const std::string& type : types) {
    if (!IsKnownSyncType(type)) {
      std::move(callback).Run(false);
      return;
    }
    // Why skip repeats: the list is a set.
    if (seen.insert(type).second) {
      list.Append(type);
    }
  }
  // Works offline: the types are this profile's pref; sync reads them later.
  profile_->GetPrefs()->SetList(eg::pref_names::kSyncEnabledTypes,
                                std::move(list));
  std::move(callback).Run(true);
}

void EgAccountPageHandler::RevokeDevice(const std::string& device_id,
                                        RevokeDeviceCallback callback) {
  AccountResult why_not = AccountResult::kFailed;
  EgAccountBackend* backend = UsableBackend(&why_not);
  if (!backend || !FieldsOk({&device_id})) {
    std::move(callback).Run(backend ? AccountResult::kFailed : why_not);
    return;
  }
  backend->RevokeDevice(
      device_id,
      base::BindOnce(
          [](base::WeakPtr<EgAccountPageHandler> self,
             RevokeDeviceCallback callback, AccountCallResult result) {
            std::move(callback).Run(ToMojo(result));
            if (self && result == AccountCallResult::kOk) {
              self->PushPageData();
            }
          },
          weak_factory_.GetWeakPtr(), std::move(callback)));
}

// ---- Backup (works with no server) -----------------------------------------

void EgAccountPageHandler::BackUpNow(const std::string& passphrase,
                                     BackUpNowCallback callback) {
  if (backup_job_
#if BUILDFLAG(IS_WIN)
      || authenticator_
#endif
  ) {
    std::move(callback).Run(BackupResult::kBusy, {}, std::string());
    return;
  }
  if (passphrase.size() < eg::backup::kMinPassphraseChars ||
      passphrase.size() > kMaxFieldChars) {
    std::move(callback).Run(BackupResult::kPassphraseTooShort, {},
                            std::string());
    return;
  }
#if BUILDFLAG(IS_WIN)
  // Why ask Windows first: the file holds every saved password, the same as
  // Chromium's password export, which also asks (DM14). A PC with no sign-in
  // method set up can't ask; the backup passphrase still protects the file.
  authenticator_ = std::make_unique<AuthenticatorWin>();
  if (authenticator_->CanAuthenticateWithScreenLock()) {
    authenticator_->AuthenticateUser(
        u"Xenon wants to back up your saved passwords.",
        base::BindOnce(&EgAccountPageHandler::OnReauthForBackup,
                       weak_factory_.GetWeakPtr(), passphrase,
                       std::move(callback)));
    return;
  }
#endif
  OnReauthForBackup(passphrase, std::move(callback), /*authenticated=*/true);
}

void EgAccountPageHandler::OnReauthForBackup(std::string passphrase,
                                             BackUpNowCallback callback,
                                             bool authenticated) {
#if BUILDFLAG(IS_WIN)
  authenticator_.reset();
#endif
  if (!authenticated) {
    Wipe(passphrase);
    std::move(callback).Run(BackupResult::kReauthFailed, {}, std::string());
    return;
  }
  backup_job_ = std::make_unique<eg::backup::EgBackupJob>();
  backup_job_->Backup(
      std::move(passphrase),
      base::BindOnce(&EgAccountPageHandler::OnBackupDone,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void EgAccountPageHandler::OnBackupDone(BackUpNowCallback callback,
                                        BackupResult result,
                                        std::vector<uint8_t> file) {
  // Why DeleteSoon: this runs inside the job's own callback.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(backup_job_));
  const std::string name =
      result == BackupResult::kOk
          ? eg::backup::EgBackupJob::MakeFileName(base::Time::Now())
          : std::string();
  std::move(callback).Run(result, file, name);
}

void EgAccountPageHandler::RestoreBackup(const std::vector<uint8_t>& file,
                                         const std::string& passphrase,
                                         RestoreBackupCallback callback) {
  if (backup_job_
#if BUILDFLAG(IS_WIN)
      || authenticator_
#endif
  ) {
    std::move(callback).Run(BackupResult::kBusy, 0, 0);
    return;
  }
  if (passphrase.empty() || passphrase.size() > kMaxFieldChars) {
    std::move(callback).Run(BackupResult::kWrongPassphraseOrDamaged, 0, 0);
    return;
  }
  // Why no Windows check here: restoring only adds what the file holds, and
  // the file's passphrase is the proof.
  backup_job_ = std::make_unique<eg::backup::EgBackupJob>();
  backup_job_->Restore(
      file, passphrase,
      base::BindOnce(&EgAccountPageHandler::OnRestoreDone,
                     weak_factory_.GetWeakPtr(), std::move(callback)));
}

void EgAccountPageHandler::OnRestoreDone(RestoreBackupCallback callback,
                                         BackupResult result,
                                         uint32_t profiles,
                                         uint32_t passwords) {
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(backup_job_));
  std::move(callback).Run(result, profiles, passwords);
  PushPageData();
}

}  // namespace eg::account
