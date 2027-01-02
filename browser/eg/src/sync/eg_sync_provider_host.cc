// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/sync/eg_sync_provider_host.h"

#include <algorithm>
#include <string_view>
#include <limits>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "crypto/secure_util.h"
#include "net/base/net_errors.h"

namespace eg::sync {

namespace {

using browser_sync::PrivateSyncProviderHost;
using browser_sync::mojom::PrivateSyncError;
using browser_sync::mojom::PrivateSyncSetupStep;
using browser_sync::mojom::PrivateSyncState;
using HttpResponse = EgAccountService::HttpResponse;
using VaultRequest = EgAccountService::VaultRequest;
using Response = PrivateSyncProviderHost::Response;
using Result = PrivateSyncProviderHost::Result;

// Auto setup retries (R7): 30 s, 60 s, then it waits for the next login.
constexpr int kMaxSetupFailures = 3;
constexpr base::TimeDelta kFirstRetryDelay = base::Seconds(30);

// Section 5.2 limits (Helium sync_vault_limits.h).
constexpr size_t kMaxObjectIdBytes = 64;
constexpr size_t kMaxObjectBytes = 16u * 1024 * 1024;
constexpr size_t kMaxJsonBytes = 64 * 1024;

class HostFactory final : public ProfileKeyedServiceFactory {
 public:
  static HostFactory* GetInstance() {
    static base::NoDestructor<HostFactory> instance;
    return instance.get();
  }

  EgSyncProviderHost* Get(Profile* profile) {
    return static_cast<EgSyncProviderHost*>(
        GetServiceForBrowserContext(profile, /*create=*/true));
  }

 private:
  friend class base::NoDestructor<HostFactory>;

  // Why the same selection as PrivateSyncCoordinator: the coordinator of an
  // incognito window is its original profile's, and so is this host.
  HostFactory()
      : ProfileKeyedServiceFactory(
            "EgSyncProviderHost",
            ProfileSelections::BuildRedirectedInIncognito()) {}

  // Why at profile start: the host creates EgAccountService, which
  // registers the account page's backend; the page needs it at once.
  bool ServiceIsCreatedWithBrowserContext() const override { return true; }

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override {
    return std::make_unique<EgSyncProviderHost>(
        Profile::FromBrowserContext(context));
  }
};

bool ValidObjectId(const std::string& id) {
  return !id.empty() && id.size() <= kMaxObjectIdBytes && id != "." &&
         id != ".." && std::ranges::all_of(id, [](char c) {
           return base::IsAsciiAlphaNumeric(c) || c == '-' || c == '_' ||
                  c == '.';
         });
}

// A revision (the ETag's value without quotes) that is safe to send back in
// If-Match: 1-128 RFC 7230 token characters, so no quote, space, control
// byte or line break can reach the header.
bool ValidRevision(const std::string& revision) {
  constexpr std::string_view kTokenPunctuation = "!#$%&'*+-.^_`|~";
  return !revision.empty() && revision.size() <= 128 &&
         std::ranges::all_of(revision, [&](char c) {
           return base::IsAsciiAlphaNumeric(c) ||
                  kTokenPunctuation.find(c) != std::string_view::npos;
         });
}

Response Success(Result result) {
  return Response(std::move(result));
}

Response EmptySuccess(HttpResponse) {
  return Success(Result());
}

PrivateSyncProviderHost::Failure MakeFailure(
    PrivateSyncProviderHost::Error error,
    std::optional<std::string> message = std::nullopt) {
  return {error, std::move(message)};
}

}  // namespace

// static
EgSyncProviderHost* EgSyncProviderHost::GetForProfile(Profile* profile) {
  return HostFactory::GetInstance()->Get(profile);
}

// static
ProfileKeyedServiceFactory* EgSyncProviderHost::GetFactory() {
  return HostFactory::GetInstance();
}

EgSyncProviderHost::EgSyncProviderHost(Profile* profile)
    : profile_(profile), account_(EgAccountService::Get()) {
  if (account_) {
    account_observation_.Observe(account_.get());
    was_signed_in_ = account_->IsSignedIn();
  }
}

EgSyncProviderHost::~EgSyncProviderHost() = default;

void EgSyncProviderHost::AttachCoordinator(
    browser_sync::mojom::PrivateSyncHandler* coordinator) {
  coordinator_ = coordinator;
  // Why posted: the coordinator is still being built by its factory; its
  // SetPage() answers with a status built from this host and the profile.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&EgSyncProviderHost::BindCoordinator,
                                weak_ptr_factory_.GetWeakPtr()));
}

void EgSyncProviderHost::BindCoordinator() {
  if (!coordinator_ || page_receiver_.is_bound()) {
    return;
  }
  coordinator_->SetPage(page_receiver_.BindNewPipeAndPassRemote());
  page_receiver_.set_disconnect_handler(base::BindOnce(
      [](base::WeakPtr<EgSyncProviderHost> self) {
        if (self) {
          // The coordinator is shutting down.
          self->coordinator_ = nullptr;
          self->last_status_.reset();
        }
      },
      weak_ptr_factory_.GetWeakPtr()));
}

std::string EgSyncProviderHost::VaultUuid() const {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return std::string();
  }
  ProfileAttributesEntry* entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile_->GetPath());
  return entry ? entry->GetEgProfileId() : std::string();
}

std::vector<EgSyncProviderHost::Provider> EgSyncProviderHost::GetProviders()
    const {
  if (!account_ || account_->GetAccountInfo().status ==
                       EgAccountService::Status::kNotConfigured) {
    return {};
  }
  Provider provider;
  provider.kind = Kind::kEgNative;
  provider.id = kEgProviderId;
  provider.name = "Xenon account";
  // Why an account key: the vault key is wrapped with the account KEK, so a
  // new PC gets it back from the login alone (no per-profile recovery key).
  provider.account_key_reason =
      "Your Xenon account keeps this profile's sync key, end-to-end "
      "encrypted with your passphrase.";
  provider.fixed_vault_uuid = VaultUuid();
  return {std::move(provider)};
}

std::optional<EgSyncProviderHost::State> EgSyncProviderHost::GetProviderState(
    const std::string& provider_id) const {
  if (provider_id != kEgProviderId || GetProviders().empty()) {
    return std::nullopt;
  }
  if (!account_->IsSignedIn()) {
    return State::kAuthRequired;
  }
  if (offline_) {
    return State::kOffline;
  }
  if (quota_exceeded_) {
    return State::kQuotaExceeded;
  }
  return State::kReady;
}

bool EgSyncProviderHost::Check(const std::string& provider_id,
                               const std::string* vault_uuid,
                               ResponseCallback& callback) {
  if (provider_id != kEgProviderId || !account_) {
    Fail(std::move(callback), Error::kUnsupported);
    return false;
  }
  if (!account_->IsSignedIn()) {
    Fail(std::move(callback), Error::kAuthRequired);
    return false;
  }
  // Why: a profile only ever reads and writes its own vault, whatever the
  // account holds.
  if (vault_uuid && (vault_uuid->empty() || *vault_uuid != VaultUuid())) {
    Fail(std::move(callback), Error::kAccessDenied);
    return false;
  }
  return true;
}

void EgSyncProviderHost::Configure(const std::string& provider_id,
                                   ResponseCallback callback) {
  if (!Check(provider_id, nullptr, callback)) {
    return;
  }
  Answer(Track(std::move(callback)), Success(Result()));
}

void EgSyncProviderHost::ListVaults(const std::string& provider_id,
                                    ResponseCallback callback) {
  if (!Check(provider_id, nullptr, callback)) {
    return;
  }
  VaultRequest request;
  request.method = "GET";
  request.path = "/v1/vaults";
  request.max_response_bytes = kMaxJsonBytes;
  Send(std::move(request),
       base::BindOnce(
           [](const EgAccountService* account, std::string own_uuid,
              HttpResponse response) -> Response {
             std::optional<base::ListValue> list = base::JSONReader::ReadList(
                 response.body, base::JSON_PARSE_RFC);
             if (!list) {
               return base::unexpected(MakeFailure(Error::kInvalidData));
             }
             Result result;
             for (const base::Value& item : *list) {
               const base::DictValue* dict = item.GetIfDict();
               const std::string* uuid =
                   dict ? dict->FindString("uuid") : nullptr;
               const std::string* name =
                   dict ? dict->FindString("name") : nullptr;
               // Only this profile's own vault is offered.
               if (uuid && name && *uuid == own_uuid) {
                 result.vaults.push_back(
                     {*uuid, account->OpenVaultName(*uuid, *name)});
               }
             }
             return Success(std::move(result));
           },
           // Why unretained: EgAccountService is never destroyed.
           base::Unretained(account_.get()), VaultUuid()),
       std::move(callback));
}

void EgSyncProviderHost::CreateVault(const std::string& provider_id,
                                     const std::string& vault_uuid,
                                     const std::string& name,
                                     ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  base::DictValue body;
  body.Set("uuid", vault_uuid);
  body.Set("name", account_->SealVaultName(vault_uuid, name));
  VaultRequest request;
  request.method = "POST";
  request.path = "/v1/vaults";
  request.body = base::WriteJson(body).value_or(std::string());
  request.content_type = "application/json";
  request.max_response_bytes = kMaxJsonBytes;
  Send(std::move(request), base::BindOnce(&EmptySuccess), std::move(callback));
}

void EgSyncProviderHost::ReadObject(const std::string& provider_id,
                                    const std::string& vault_uuid,
                                    const std::string& object_id,
                                    size_t max_bytes,
                                    ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  if (!ValidObjectId(object_id)) {
    Fail(std::move(callback), Error::kInvalidData);
    return;
  }
  const size_t limit = std::min(max_bytes, kMaxObjectBytes);
  VaultRequest request;
  request.method = "GET";
  request.path = "/v1/vaults/" + vault_uuid + "/objects/" + object_id +
                 "?max_bytes=" + base::NumberToString(limit);
  request.max_response_bytes = limit;
  Send(std::move(request),
       base::BindOnce([](HttpResponse response) -> Response {
         if (!ValidRevision(response.etag)) {
           return base::unexpected(MakeFailure(Error::kInvalidData));
         }
         Result result;
         result.data.assign(response.body.begin(), response.body.end());
         result.revision = std::move(response.etag);
         return Success(std::move(result));
       }),
       std::move(callback));
}

void EgSyncProviderHost::WriteObject(
    const std::string& provider_id,
    const std::string& vault_uuid,
    const std::string& object_id,
    std::vector<uint8_t> data,
    std::optional<std::string> expected_revision,
    std::optional<uint32_t> retention_epoch,
    ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  if (!ValidObjectId(object_id) || data.size() > kMaxObjectBytes ||
      (expected_revision && !ValidRevision(*expected_revision)) ||
      (retention_epoch &&
       *retention_epoch >
           static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))) {
    Fail(std::move(callback), Error::kInvalidData);
    return;
  }
  VaultRequest request;
  request.method = "PUT";
  request.path = "/v1/vaults/" + vault_uuid + "/objects/" + object_id;
  request.body.assign(data.begin(), data.end());
  request.content_type = "application/octet-stream";
  if (expected_revision) {
    request.headers.emplace_back("If-Match", "\"" + *expected_revision + "\"");
  } else {
    request.headers.emplace_back("If-None-Match", "*");
  }
  if (retention_epoch) {
    request.headers.emplace_back("X-Retention-Epoch",
                                 base::NumberToString(*retention_epoch));
  }
  request.max_response_bytes = kMaxJsonBytes;
  Send(std::move(request),
       base::BindOnce([](HttpResponse response) -> Response {
         std::optional<base::DictValue> dict =
             base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
         const std::string* revision =
             dict ? dict->FindString("revision") : nullptr;
         if (!revision || !ValidRevision(*revision)) {
           return base::unexpected(MakeFailure(Error::kInvalidData));
         }
         Result result;
         result.revision = *revision;
         return Success(std::move(result));
       }),
       std::move(callback));
}

void EgSyncProviderHost::CollectEpochs(const std::string& provider_id,
                                       const std::string& vault_uuid,
                                       uint32_t minimum_retained_epoch,
                                       ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  if (minimum_retained_epoch >
      static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
    Fail(std::move(callback), Error::kInvalidData);
    return;
  }
  base::DictValue body;
  body.Set("min_epoch", static_cast<int>(minimum_retained_epoch));
  VaultRequest request;
  request.method = "POST";
  request.path = "/v1/vaults/" + vault_uuid + "/collect";
  request.body = base::WriteJson(body).value_or(std::string());
  request.content_type = "application/json";
  request.max_response_bytes = kMaxJsonBytes;
  Send(std::move(request), base::BindOnce(&EmptySuccess), std::move(callback));
}

void EgSyncProviderHost::WrapKey(const std::string& provider_id,
                                 const std::string& vault_uuid,
                                 std::vector<uint8_t> vault_key,
                                 ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  std::optional<std::vector<uint8_t>> envelope =
      account_->WrapVaultKey(vault_uuid, vault_key);
  crypto::SecureZeroBuffer(vault_key);
  if (!envelope) {
    Fail(std::move(callback), Error::kTemporaryError);
    return;
  }
  Result result;
  result.key_envelope = std::move(*envelope);
  Answer(Track(std::move(callback)), Success(std::move(result)));
}

void EgSyncProviderHost::UnwrapKey(const std::string& provider_id,
                                   const std::string& vault_uuid,
                                   std::vector<uint8_t> key_envelope,
                                   ResponseCallback callback) {
  if (!Check(provider_id, &vault_uuid, callback)) {
    return;
  }
  std::optional<std::vector<uint8_t>> vault_key =
      account_->UnwrapVaultKey(vault_uuid, key_envelope);
  if (!vault_key) {
    // Wrapped by another account's KEK, or damaged.
    Fail(std::move(callback), Error::kAccessDenied);
    return;
  }
  Result result;
  result.vault_key = std::move(*vault_key);
  Answer(Track(std::move(callback)), Success(std::move(result)));
}

void EgSyncProviderHost::CancelRequests(const std::string& provider_id) {
  if (provider_id != kEgProviderId) {
    return;
  }
  if (account_) {
    account_->CancelRequests(this);
  }
  std::map<uint64_t, ResponseCallback> requests;
  requests.swap(requests_);
  for (auto& [id, callback] : requests) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(callback),
                       Response(base::unexpected(MakeFailure(Error::kAborted)))));
  }
}

void EgSyncProviderHost::AddObserver(
    PrivateSyncProviderHost::Observer* observer) {
  observers_.AddObserver(observer);
}

void EgSyncProviderHost::RemoveObserver(
    PrivateSyncProviderHost::Observer* observer) {
  observers_.RemoveObserver(observer);
}

base::WeakPtr<browser_sync::PrivateSyncProviderHost>
EgSyncProviderHost::GetWeakPtr() {
  return weak_ptr_factory_.GetWeakPtr();
}

void EgSyncProviderHost::Shutdown() {
  retry_timer_.Stop();
  page_receiver_.reset();
  coordinator_ = nullptr;
  last_status_.reset();
  CancelRequests(kEgProviderId);
  account_observation_.Reset();
}

uint64_t EgSyncProviderHost::Track(ResponseCallback callback) {
  const uint64_t id = ++next_request_id_;
  requests_.emplace(id, std::move(callback));
  return id;
}

void EgSyncProviderHost::Answer(uint64_t id, Response response) {
  auto node = requests_.extract(id);
  if (node.empty()) {
    return;  // Canceled.
  }
  // Why posted: the coordinator and the transport expect the answer after
  // their call returns.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(node.mapped()), std::move(response)));
}

void EgSyncProviderHost::Fail(ResponseCallback callback, Error error) {
  Answer(Track(std::move(callback)), base::unexpected(MakeFailure(error)));
}

void EgSyncProviderHost::Send(
    VaultRequest request,
    base::OnceCallback<Response(HttpResponse)> parse,
    ResponseCallback callback) {
  const uint64_t id = Track(std::move(callback));
  account_->SendVaultRequest(
      this, std::move(request),
      base::BindOnce(&EgSyncProviderHost::OnHttp,
                     weak_ptr_factory_.GetWeakPtr(), id, std::move(parse)));
}

void EgSyncProviderHost::OnHttp(
    uint64_t id,
    base::OnceCallback<Response(HttpResponse)> parse,
    HttpResponse response) {
  if (response.status >= 200 && response.status < 300) {
    SetOffline(false);
    Answer(id, std::move(parse).Run(std::move(response)));
    return;
  }
  Answer(id, base::unexpected(FailureFor(response)));
}

browser_sync::PrivateSyncProviderHost::Failure EgSyncProviderHost::FailureFor(
    const HttpResponse& response) {
  if (response.aborted) {
    return MakeFailure(Error::kAborted);
  }
  if (response.status == 0) {
    SetOffline(true);
    return MakeFailure(response.net_error == net::ERR_TIMED_OUT
                           ? Error::kTemporaryError
                           : Error::kNetworkError);
  }
  SetOffline(false);
  switch (response.status) {
    case 401:
      return MakeFailure(Error::kAuthRequired,
                         "Log in again on chrome://eg-account");
    case 403:
    case 409:
      return MakeFailure(Error::kAccessDenied);
    case 404:
      return MakeFailure(Error::kNotFound);
    case 412:
      return MakeFailure(Error::kConflict);
    case 400:
    case 413:
    case 428:
      return MakeFailure(Error::kInvalidData);
    case 429:
    case 503:
      return MakeFailure(Error::kTemporaryError);
    case 507:
      if (!quota_exceeded_) {
        quota_exceeded_ = true;
        NotifyProvidersChanged();
      }
      return MakeFailure(Error::kQuotaExceeded);
    default:
      return MakeFailure(response.status >= 500 ? Error::kTemporaryError
                                                : Error::kInvalidData);
  }
}

void EgSyncProviderHost::SetOffline(bool offline) {
  if (offline_ == offline) {
    return;
  }
  offline_ = offline;
  NotifyProvidersChanged();
}

void EgSyncProviderHost::NotifyProvidersChanged() {
  for (PrivateSyncProviderHost::Observer& observer : observers_) {
    observer.OnProvidersChanged();
  }
}

void EgSyncProviderHost::OnAccountChanged() {
  const bool signed_in = account_->IsSignedIn();
  if (signed_in && !was_signed_in_) {
    // A new login: set up again, even where the user disconnected before.
    setup_done_ = false;
    gave_up_ = false;
    setup_failures_ = 0;
    quota_exceeded_ = false;
  }
  was_signed_in_ = signed_in;
  NotifyProvidersChanged();
  MaybeSetUp(/*retrying=*/false);
}

void EgSyncProviderHost::StatusChanged(
    browser_sync::mojom::PrivateSyncStatusPtr status) {
  last_status_ = std::move(status);
  MaybeSetUp(/*retrying=*/false);
}

void EgSyncProviderHost::MaybeSetUp(bool retrying) {
  if (!coordinator_ || !last_status_ || !account_ || !account_->IsSignedIn() ||
      account_->IsRestoring() || retry_timer_.IsRunning() || gave_up_ ||
      last_status_->busy) {
    return;
  }
  const std::string own_uuid = VaultUuid();
  if (own_uuid.empty()) {
    return;
  }
  const browser_sync::mojom::PrivateSyncStatus& status = *last_status_;
  if (status.setup) {
    // Someone set up another provider on the private sync page.
    if (status.setup->provider->id != kEgProviderId) {
      return;
    }
    if (status.error != PrivateSyncError::kNone && !retrying) {
      OnSetupError();
      return;
    }
    switch (status.setup->step) {
      case PrivateSyncSetupStep::kChoosingVault: {
        const bool exists = std::ranges::any_of(
            status.setup->vaults,
            [&](const auto& vault) { return vault->uuid == own_uuid; });
        if (exists) {
          coordinator_->ConnectVault(own_uuid);
        } else {
          // The coordinator gives the vault this provider's fixed uuid.
          std::string name = status.setup->suggested_vault_name;
          coordinator_->CreateVault(name.empty() ? std::string("Profile")
                                                 : name);
        }
        return;
      }
      case PrivateSyncSetupStep::kProtectingKey:
      case PrivateSyncSetupStep::kRecoveringKey:
        coordinator_->UseProviderKey(true);
        return;
      case PrivateSyncSetupStep::kConfiguringProvider:
      case PrivateSyncSetupStep::kSavingRecoveryKey:
      case PrivateSyncSetupStep::kEnteringRecoveryKey:
        // Not a path an account-key provider takes; stop rather than guess.
        coordinator_->CancelSetup();
        gave_up_ = true;
        return;
    }
    return;
  }
  if (status.provider) {
    // Configured (with any provider): sync runs.
    setup_done_ = true;
    return;
  }
  if (setup_done_ || status.state != PrivateSyncState::kOff) {
    return;
  }
  if (status.error != PrivateSyncError::kNone && !retrying) {
    OnSetupError();
    return;
  }
  coordinator_->SelectProvider(kEgProviderId);
}

void EgSyncProviderHost::OnSetupError() {
  if (++setup_failures_ >= kMaxSetupFailures) {
    gave_up_ = true;
    if (last_status_ && last_status_->setup) {
      coordinator_->CancelSetup();
    }
    return;
  }
  retry_timer_.Start(FROM_HERE, kFirstRetryDelay * (1 << (setup_failures_ - 1)),
                     base::BindOnce(&EgSyncProviderHost::MaybeSetUp,
                                    weak_ptr_factory_.GetWeakPtr(),
                                    /*retrying=*/true));
}

}  // namespace eg::sync
