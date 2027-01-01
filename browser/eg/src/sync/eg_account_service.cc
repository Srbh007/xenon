// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/sync/eg_account_service.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <utility>

#include "base/base64.h"
#include "base/base64url.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/sync/eg_account_backend_adapter.h"
#include "chrome/browser/eg/sync/eg_sync_crypto.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/pref_service.h"
#include "crypto/random.h"
#include "crypto/secure_util.h"
#include "net/base/load_flags.h"
#include "net/base/net_errors.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/cpp/simple_url_loader_stream_consumer.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/url_constants.h"

namespace eg::sync {

namespace {

namespace pn = eg::pref_names;

// Why an email field on top of section 4.1's SyncState: the account page
// shows who is logged in, and "log in again" fills it in.
constexpr char kStateEmail[] = "email";

// What eg-sync reports as the platform of this device (maxPlatform 32).
constexpr char kPlatform[] = "windows";
// eg-sync's maxDeviceName.
constexpr size_t kMaxDeviceNameBytes = 64;
constexpr size_t kMaxEmailBytes = 254;

// R7: every call has a timeout. 30 s covers a 16 MiB object on a slow link;
// the server's own deadline is shorter.
constexpr base::TimeDelta kRequestTimeout = base::Seconds(30);
// Access tokens live 15 min on the server; renew a minute early.
constexpr base::TimeDelta kAccessTokenLifetime = base::Minutes(14);
constexpr size_t kMaxJsonResponseBytes = 64 * 1024;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_sync_account", R"(
        semantics {
          sender: "Xenon EG account and sync"
          description:
            "Logs in to the user's Xenon sync server (eg-sync) and stores "
            "and reads each profile's end-to-end encrypted sync vault. The "
            "server receives only a login key derived from the passphrase "
            "on this PC, wrapped keys and encrypted data."
          trigger:
            "The user logs in, registers, recovers or changes the "
            "passphrase on chrome://eg-account; then sync cycles of every "
            "profile that syncs."
          internal {
            contacts {
              owners: "xenon-team"
            }
          }
          user_data {
            type: EMAIL
            type: ACCESS_TOKEN
            type: SENSITIVE_URL
          }
          data:
            "Email, derived login key (never the passphrase), wrapped keys, "
            "the fixed device name 'Xenon on Windows', vault names sealed "
            "with the account key (the server never sees profile names), "
            "access and refresh tokens, encrypted sync objects."
          destination: OTHER
          destination_other: "The Xenon sync server in eg.sync.server_url."
          last_reviewed: "2027-01-01"
        }
        policy {
          cookies_allowed: NO
          setting:
            "Nothing is sent until the user logs in on chrome://eg-account; "
            "logging out stops it."
          policy_exception_justification: "Not implemented."
        })");

using Error = EgAccountService::Error;
using HttpResponse = EgAccountService::HttpResponse;
using Result = EgAccountService::Result;

Result MakeResult(Error error,
                  std::optional<base::TimeDelta> retry_after = std::nullopt) {
  Result result;
  result.error = error;
  result.retry_after = retry_after;
  return result;
}

// One mapping for every account route (section 5.2 error columns).
Result ResultFor(const HttpResponse& response) {
  if (response.aborted || response.status == 0) {
    return MakeResult(Error::kNetwork);
  }
  if (response.status >= 200 && response.status < 300) {
    return MakeResult(Error::kNone);
  }
  switch (response.status) {
    case 400:
    case 413:
      return MakeResult(Error::kInvalidInput);
    case 401:
      return MakeResult(Error::kBadLogin);
    case 403:
      return MakeResult(Error::kBadInvite);
    case 429:
      return MakeResult(Error::kRateLimited, response.retry_after);
    case 503:
      return MakeResult(Error::kServerBusy, response.retry_after);
    default:
      return MakeResult(Error::kServer);
  }
}

std::string NormalizeEmail(std::string_view email) {
  return base::ToLowerASCII(base::TrimWhitespaceASCII(email, base::TRIM_ALL));
}

bool ValidEmail(const std::string& email) {
  const size_t at = email.find('@');
  return !email.empty() && email.size() <= kMaxEmailBytes &&
         at != std::string::npos && at > 0 && at + 1 < email.size() &&
         email.find('@', at + 1) == std::string::npos;
}

std::string DeviceName(const std::string& name) {
  std::string out;
  base::TruncateUTF8ToByteSize(
      std::string(base::TrimWhitespaceASCII(name, base::TRIM_ALL)),
      kMaxDeviceNameBytes, &out);
  return out.empty() ? std::string("Xenon") : out;
}

void ZeroString(std::string& value) {
  crypto::SecureZeroBuffer(base::as_writable_byte_span(value));
  value.clear();
}

std::string ToJson(const base::DictValue& dict) {
  return base::WriteJson(dict).value_or(std::string());
}

std::optional<base::DictValue> ParseDict(const HttpResponse& response) {
  return base::JSONReader::ReadDict(response.body, base::JSON_PARSE_RFC);
}

std::optional<std::vector<uint8_t>> FindBytes(const base::DictValue& dict,
                                              std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? base::Base64Decode(*value) : std::nullopt;
}

// Why read the JWT without checking it: the account id is only shown; the
// server checks the token on every call.
std::string SubjectOf(const std::string& access_token) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      access_token, ".", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL);
  if (parts.size() != 3) {
    return std::string();
  }
  std::optional<std::vector<uint8_t>> payload = base::Base64UrlDecode(
      parts[1], base::Base64UrlDecodePolicy::IGNORE_PADDING);
  if (!payload) {
    return std::string();
  }
  std::optional<base::DictValue> claims = base::JSONReader::ReadDict(
      base::as_string_view(*payload), base::JSON_PARSE_RFC);
  const std::string* sub = claims ? claims->FindString("sub") : nullptr;
  return sub ? *sub : std::string();
}

std::optional<base::TimeDelta> RetryAfter(
    const net::HttpResponseHeaders& headers) {
  std::optional<std::string> value = headers.GetNormalizedHeader("Retry-After");
  int seconds = 0;
  if (!value || !base::StringToInt(*value, &seconds) || seconds < 0) {
    return std::nullopt;
  }
  return base::Seconds(seconds);
}

std::string Unquote(std::string value) {
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

// Thread-pool steps. Why off the UI thread: Argon2id takes about 64 MB and
// tenths of a second on purpose.
struct RegisterMaterial {
  std::vector<uint8_t> salt;
  std::unique_ptr<DerivedKeys> keys;      // login_key, passphrase_key
  std::vector<uint8_t> recovery_secret;   // the 24 words
  std::unique_ptr<DerivedKeys> recovery;  // recovery keys and the KEK
  std::vector<uint8_t> wrapped_data_key;
  std::vector<uint8_t> recovery_wrapped_data_key;
  ~RegisterMaterial() { crypto::SecureZeroBuffer(recovery_secret); }
};

std::unique_ptr<RegisterMaterial> MakeRegisterMaterial(
    SecretString passphrase) {
  auto material = std::make_unique<RegisterMaterial>();
  material->salt = crypto::RandBytesAsVector(kKdfSaltBytes);
  material->keys =
      DeriveFromPassphrase(passphrase.get(), material->salt, KdfParams());
  material->recovery_secret = NewRecoverySecret();
  material->recovery = DeriveFromRecoverySecret(material->recovery_secret);
  if (!material->keys || !material->recovery) {
    return nullptr;
  }
  material->wrapped_data_key = WrapKey(material->keys->wrapping_key,
                                       material->recovery->kek, kKekPurpose);
  material->recovery_wrapped_data_key =
      WrapKey(material->recovery->wrapping_key, material->recovery->kek,
              kKekPurpose);
  if (material->wrapped_data_key.empty() ||
      material->recovery_wrapped_data_key.empty()) {
    return nullptr;
  }
  return material;
}

std::unique_ptr<DerivedKeys> DeriveOffThread(SecretString passphrase,
                                             std::vector<uint8_t> salt,
                                             KdfParams params) {
  return DeriveFromPassphrase(passphrase.get(), salt, params);
}

// A new salt and keys for a new passphrase (rewrap, recover).
struct NewKeys {
  std::vector<uint8_t> salt;
  std::unique_ptr<DerivedKeys> keys;
};

std::unique_ptr<NewKeys> MakeNewKeys(SecretString passphrase) {
  auto out = std::make_unique<NewKeys>();
  out->salt = crypto::RandBytesAsVector(kKdfSaltBytes);
  out->keys = DeriveFromPassphrase(passphrase.get(), out->salt, KdfParams());
  return out->keys ? std::move(out) : nullptr;
}

// Both the current keys (from prelogin's salt) and the new ones.
struct RewrapKeys {
  std::unique_ptr<DerivedKeys> current;
  std::unique_ptr<NewKeys> next;
};

std::unique_ptr<RewrapKeys> MakeRewrapKeys(SecretString current,
                                           std::vector<uint8_t> salt,
                                           KdfParams params,
                                           SecretString next) {
  auto out = std::make_unique<RewrapKeys>();
  out->current = DeriveOffThread(std::move(current), std::move(salt), params);
  out->next = MakeNewKeys(std::move(next));
  return out->current && out->next ? std::move(out) : nullptr;
}

constexpr base::TaskTraits kKdfTaskTraits = {
    base::TaskPriority::USER_BLOCKING,
    base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN};

std::unique_ptr<EgAccountService>& Instance() {
  static base::NoDestructor<std::unique_ptr<EgAccountService>> instance;
  return *instance;
}

}  // namespace

namespace {

// Reads a response body of at most `max_bytes` and gives up as soon as more
// arrives, so a hostile or broken server can't make the PC buffer an
// unbounded body (objects reach 16 MiB, over DownloadToString's 5 MiB cap).
class BoundedBodyReader final : public network::SimpleURLLoaderStreamConsumer {
 public:
  using DoneCallback = base::OnceCallback<void(std::optional<std::string>)>;

  BoundedBodyReader(size_t max_bytes, DoneCallback done)
      : max_bytes_(max_bytes), done_(std::move(done)) {}
  ~BoundedBodyReader() override = default;

  // network::SimpleURLLoaderStreamConsumer:
  void OnDataReceived(std::string_view data,
                      base::OnceClosure resume) override {
    if (data.size() > max_bytes_ - body_.size()) {
      body_.clear();
      // Runs OnSent(), which deletes the loader and this reader: touch
      // nothing after it.
      std::move(done_).Run(std::nullopt);
      return;
    }
    body_.append(data);
    std::move(resume).Run();
  }
  void OnComplete(bool success) override {
    std::optional<std::string> body;
    if (success) {
      body = std::move(body_);
    }
    std::move(done_).Run(std::move(body));
  }
  void OnRetry(base::OnceClosure start_retry) override {
    body_.clear();
    std::move(start_retry).Run();
  }

 private:
  const size_t max_bytes_;
  std::string body_;
  DoneCallback done_;
};

}  // namespace

struct EgAccountService::Pending {
  // Why an integer: the owner is only a tag compared in CancelRequests(),
  // never dereferenced (and a raw pointer field trips the raw_ptr check).
  uintptr_t owner = 0;
  std::unique_ptr<network::SimpleURLLoader> loader;
  // Set for bodies over 5 MiB (see BoundedBodyReader).
  std::unique_ptr<BoundedBodyReader> reader;
  HttpCallback callback;
};

EgAccountService::HttpResponse::HttpResponse() = default;
EgAccountService::HttpResponse::HttpResponse(const HttpResponse&) = default;
EgAccountService::HttpResponse& EgAccountService::HttpResponse::operator=(
    const HttpResponse&) = default;
EgAccountService::HttpResponse::HttpResponse(HttpResponse&&) = default;
EgAccountService::HttpResponse& EgAccountService::HttpResponse::operator=(
    HttpResponse&&) = default;
EgAccountService::HttpResponse::~HttpResponse() = default;

EgAccountService::AccountInfo::AccountInfo() = default;
EgAccountService::AccountInfo::AccountInfo(const AccountInfo&) = default;
EgAccountService::AccountInfo& EgAccountService::AccountInfo::operator=(
    const AccountInfo&) = default;
EgAccountService::AccountInfo::~AccountInfo() = default;

EgAccountService::Device::Device() = default;
EgAccountService::Device::Device(const Device&) = default;
EgAccountService::Device& EgAccountService::Device::operator=(const Device&) =
    default;
EgAccountService::Device::~Device() = default;

EgAccountService::Vault::Vault() = default;
EgAccountService::Vault::Vault(const Vault&) = default;
EgAccountService::Vault& EgAccountService::Vault::operator=(const Vault&) =
    default;
EgAccountService::Vault::~Vault() = default;

EgAccountService::VaultRequest::VaultRequest() = default;
EgAccountService::VaultRequest::VaultRequest(const VaultRequest&) = default;
EgAccountService::VaultRequest& EgAccountService::VaultRequest::operator=(
    const VaultRequest&) = default;
EgAccountService::VaultRequest::VaultRequest(VaultRequest&&) = default;
EgAccountService::VaultRequest& EgAccountService::VaultRequest::operator=(
    VaultRequest&&) = default;
EgAccountService::VaultRequest::~VaultRequest() = default;

// static
EgAccountService* EgAccountService::Get() {
  std::unique_ptr<EgAccountService>& instance = Instance();
  // Why lazy: no browser_process_impl.cc hunk (another lane's file); the
  // first profile's provider host creates it, after Local State, OSCrypt and
  // the system network context exist.
  if (!instance && g_browser_process && g_browser_process->local_state() &&
      g_browser_process->os_crypt_async() &&
      g_browser_process->shared_url_loader_factory()) {
    instance = std::make_unique<EgAccountService>(
        g_browser_process->local_state(),
        g_browser_process->shared_url_loader_factory(),
        g_browser_process->os_crypt_async());
    // chrome://eg-account reaches the service through this adapter.
    EgAccountBackendAdapter::CreateFor(*instance);
  }
  return instance.get();
}

EgAccountService::EgAccountService(
    PrefService* local_state,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    os_crypt_async::OSCryptAsync* os_crypt)
    : local_state_(local_state),
      url_loader_factory_(std::move(url_loader_factory)) {
  CHECK(local_state_);
  CHECK(os_crypt);
  os_crypt->GetInstance(base::BindOnce(&EgAccountService::OnEncryptorReady,
                                       weak_ptr_factory_.GetWeakPtr()));
}

EgAccountService::~EgAccountService() {
  crypto::SecureZeroBuffer(kek_);
  ZeroString(refresh_token_);
  ZeroString(access_token_);
}

void EgAccountService::OnEncryptorReady(
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  encryptor_ = std::move(encryptor);
  Status status = Status::kSignedOut;
  const base::DictValue* state =
      local_state_->FindPreference(pn::kSyncState)
          ? &local_state_->GetDict(pn::kSyncState)
          : nullptr;
  if (state) {
    if (const std::string* email = state->FindString(kStateEmail)) {
      email_ = *email;
    }
    const std::string* account_id = state->FindString(pn::kSyncStateAccountId);
    const std::string* device_id = state->FindString(pn::kSyncStateDeviceId);
    std::optional<std::vector<uint8_t>> kek =
        FindBytes(*state, pn::kSyncStateWrappedKek);
    std::optional<std::vector<uint8_t>> refresh =
        FindBytes(*state, pn::kSyncStateRefreshToken);
    std::optional<std::string> plain_kek =
        encryptor_ && kek ? encryptor_->DecryptData(*kek) : std::nullopt;
    std::optional<std::string> plain_refresh =
        encryptor_ && refresh ? encryptor_->DecryptData(*refresh)
                              : std::nullopt;
    if (account_id && device_id && plain_kek &&
        plain_kek->size() == kKeyBytes && plain_refresh &&
        !plain_refresh->empty()) {
      account_id_ = *account_id;
      device_id_ = *device_id;
      kek_.assign(plain_kek->begin(), plain_kek->end());
      refresh_token_ = std::move(*plain_refresh);
      status = Status::kSignedIn;
    } else if (kek || refresh) {
      // The OS key store can't open them (new Windows account, restored
      // folder): the user logs in again.
      LOG(WARNING) << "EG sync: stored account keys can't be opened";
      status = Status::kNeedsLogin;
    }
    if (plain_kek) {
      ZeroString(*plain_kek);
    }
    if (plain_refresh) {
      ZeroString(*plain_refresh);
    }
  }
  SetStatus(status);
}

GURL EgAccountService::ServerUrl() const {
  if (!local_state_->FindPreference(pn::kSyncServerUrl)) {
    return GURL();
  }
  const std::string& value = local_state_->GetString(pn::kSyncServerUrl);
  // Why the placeholder counts as unset: until P4-10 deploys eg-sync (Q3
  // domain), there is no server to talk to.
  GURL url(value);
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme) ||
      value == pn::kSyncServerUrlDefault) {
    return GURL();
  }
  return url;
}

GURL EgAccountService::Endpoint(const std::string& path) const {
  const GURL server = ServerUrl();
  if (!server.is_valid()) {
    return GURL();
  }
  // Why not Resolve("/v1/..."): it would drop a path prefix in the server
  // URL (https://host/sync/ -> https://host/v1/...).
  std::string base_path(server.path());
  while (!base_path.empty() && base_path.back() == '/') {
    base_path.pop_back();
  }
  // `path` may carry a query ("...?max_bytes=N").
  const size_t query_start = path.find('?');
  const std::string full_path = base_path + path.substr(0, query_start);
  const std::string query = query_start == std::string::npos
                                ? std::string()
                                : path.substr(query_start + 1);
  GURL::Replacements replacements;
  replacements.SetPathStr(full_path);
  if (query.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(query);
  }
  replacements.ClearRef();
  return server.ReplaceComponents(replacements);
}

EgAccountService::AccountInfo EgAccountService::GetAccountInfo() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  AccountInfo info;
  info.server_url = ServerUrl();
  info.status = status_;
  if (status_ != Status::kLoading && !info.server_url.is_valid()) {
    info.status = Status::kNotConfigured;
  } else if (auth_call_running_) {
    info.status = Status::kBusy;
  }
  info.email = email_;
  info.account_id = account_id_;
  info.device_id = device_id_;
  return info;
}

bool EgAccountService::IsSignedIn() const {
  return status_ == Status::kSignedIn && !kek_.empty() &&
         ServerUrl().is_valid();
}

void EgAccountService::SetStatus(Status status) {
  status_ = status;
  NotifyChanged();
}

void EgAccountService::NotifyChanged() {
  for (Observer& observer : observers_) {
    observer.OnAccountChanged();
  }
}

bool EgAccountService::BeginAuthCall() {
  if (auth_call_running_ || status_ == Status::kLoading ||
      !ServerUrl().is_valid()) {
    return false;
  }
  auth_call_running_ = true;
  NotifyChanged();
  return true;
}

void EgAccountService::EndAuthCall() {
  auth_call_running_ = false;
  NotifyChanged();
}

EgAccountService::Result EgAccountService::RefusedResult() const {
  return MakeResult(ServerUrl().is_valid() ? Error::kNotReady
                                           : Error::kNotConfigured);
}

void EgAccountService::Register(const std::string& email,
                                const std::string& invite,
                                const std::string& passphrase,
                                const std::string& device_name,
                                RegisterCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::string normalized = NormalizeEmail(email);
  const std::string code(base::TrimWhitespaceASCII(invite, base::TRIM_ALL));
  if (!ValidEmail(normalized) || code.empty() ||
      !IsPassphraseLongEnough(passphrase)) {
    std::move(callback).Run(MakeResult(Error::kInvalidInput), {});
    return;
  }
  if (!BeginAuthCall()) {
    std::move(callback).Run(RefusedResult(), {});
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kKdfTaskTraits,
      base::BindOnce(&MakeRegisterMaterial, SecretString(passphrase)),
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, std::string email,
             std::string invite, std::string device_name,
             RegisterCallback callback,
             std::unique_ptr<RegisterMaterial> material) {
            if (!self) {
              return;
            }
            if (!material) {
              self->EndAuthCall();
              std::move(callback).Run(MakeResult(Error::kCrypto), {});
              return;
            }
            base::DictValue body;
            body.Set("email", email);
            body.Set("invite", invite);
            body.Set("login_key", base::Base64Encode(material->keys->login_key));
            body.Set("kdf_salt", base::Base64Encode(material->salt));
            body.Set("kdf_params", DefaultKdfParams());
            body.Set("wrapped_data_key",
                     base::Base64Encode(material->wrapped_data_key));
            body.Set("recovery_login_key",
                     base::Base64Encode(material->recovery->login_key));
            body.Set("recovery_wrapped_data_key",
                     base::Base64Encode(material->recovery_wrapped_data_key));
            EgAccountService* service = self.get();
            service->SendJson(
                "POST", "/v1/auth/register", ToJson(body),
                /*authorized=*/false,
                base::BindOnce(
                    [](base::WeakPtr<EgAccountService> self, std::string email,
                       std::string device_name, RegisterCallback callback,
                       std::unique_ptr<RegisterMaterial> material,
                       HttpResponse response) {
                      if (!self) {
                        return;
                      }
                      Result result = ResultFor(response);
                      if (!result.ok()) {
                        self->EndAuthCall();
                        std::move(callback).Run(result, {});
                        return;
                      }
                      std::vector<std::string> words =
                          RecoveryWords(material->recovery_secret);
                      // Why log in right away with the same keys: no second
                      // Argon2 run, and the new device gets its tokens.
                      self->LoginWithKeys(
                          std::move(email), std::move(material->keys),
                          std::move(device_name),
                          base::BindOnce(
                              [](RegisterCallback callback,
                                 std::vector<std::string> words,
                                 Result result) {
                                // The account exists even if login failed;
                                // the words are shown either way.
                                std::move(callback).Run(result,
                                                        std::move(words));
                              },
                              std::move(callback), std::move(words)));
                    },
                    self, std::move(email), std::move(device_name),
                    std::move(callback), std::move(material)));
          },
          weak_ptr_factory_.GetWeakPtr(), normalized, code,
          DeviceName(device_name), std::move(callback)));
}

void EgAccountService::Login(const std::string& email,
                             const std::string& passphrase,
                             const std::string& device_name,
                             DoneCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::string normalized = NormalizeEmail(email);
  if (!ValidEmail(normalized) || passphrase.empty()) {
    std::move(callback).Run(MakeResult(Error::kInvalidInput));
    return;
  }
  if (!BeginAuthCall()) {
    std::move(callback).Run(RefusedResult());
    return;
  }
  base::DictValue body;
  body.Set("email", normalized);
  SendJson("POST", "/v1/auth/prelogin", ToJson(body), /*authorized=*/false,
           base::BindOnce(&EgAccountService::OnPrelogin,
                          weak_ptr_factory_.GetWeakPtr(), normalized,
                          SecretString(passphrase), DeviceName(device_name),
                          std::move(callback)));
}

void EgAccountService::OnPrelogin(std::string email,
                                  SecretString passphrase,
                                  std::string device_name,
                                  DoneCallback callback,
                                  HttpResponse response) {
  Result result = ResultFor(response);
  std::optional<base::DictValue> dict =
      result.ok() ? ParseDict(response) : std::nullopt;
  std::optional<std::vector<uint8_t>> salt =
      dict ? FindBytes(*dict, "kdf_salt") : std::nullopt;
  const base::DictValue* params_dict =
      dict ? dict->FindDict("kdf_params") : nullptr;
  std::optional<KdfParams> params =
      params_dict ? ParseKdfParams(*params_dict) : std::nullopt;
  if (!result.ok() || !salt || salt->size() != kKdfSaltBytes || !params) {
    EndAuthCall();
    std::move(callback).Run(result.ok() ? MakeResult(Error::kServer) : result);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kKdfTaskTraits,
      base::BindOnce(&DeriveOffThread, std::move(passphrase), std::move(*salt),
                     *params),
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, std::string email,
             std::string device_name, DoneCallback callback,
             std::unique_ptr<DerivedKeys> keys) {
            if (!self) {
              return;
            }
            if (!keys) {
              self->EndAuthCall();
              std::move(callback).Run(MakeResult(Error::kCrypto));
              return;
            }
            self->LoginWithKeys(std::move(email), std::move(keys),
                                std::move(device_name), std::move(callback));
          },
          weak_ptr_factory_.GetWeakPtr(), std::move(email),
          std::move(device_name), std::move(callback)));
}

void EgAccountService::LoginWithKeys(std::string email,
                                     std::unique_ptr<DerivedKeys> keys,
                                     std::string device_name,
                                     DoneCallback callback) {
  base::DictValue body;
  body.Set("email", email);
  body.Set("login_key", base::Base64Encode(keys->login_key));
  body.Set("device_name", device_name);
  body.Set("platform", kPlatform);
  SendJson("POST", "/v1/auth/login", ToJson(body), /*authorized=*/false,
           base::BindOnce(&EgAccountService::OnLogin,
                          weak_ptr_factory_.GetWeakPtr(), std::move(email),
                          std::move(keys), std::move(callback)));
}

void EgAccountService::OnLogin(std::string email,
                               std::unique_ptr<DerivedKeys> keys,
                               DoneCallback callback,
                               HttpResponse response) {
  Result result = ResultFor(response);
  std::optional<base::DictValue> dict =
      result.ok() ? ParseDict(response) : std::nullopt;
  const std::string* access = dict ? dict->FindString("access_token") : nullptr;
  const std::string* refresh =
      dict ? dict->FindString("refresh_token") : nullptr;
  const std::string* device = dict ? dict->FindString("device_id") : nullptr;
  std::optional<std::vector<uint8_t>> wrapped =
      dict ? FindBytes(*dict, "wrapped_data_key") : std::nullopt;
  if (!result.ok() || !access || !refresh || !device || !wrapped) {
    EndAuthCall();
    std::move(callback).Run(result.ok() ? MakeResult(Error::kServer) : result);
    return;
  }
  std::optional<std::vector<uint8_t>> kek =
      UnwrapKey(keys->wrapping_key, *wrapped, kKekPurpose);
  if (!kek || kek->size() != kKeyBytes) {
    // The server accepted the login key, so the wrapped KEK is damaged.
    EndAuthCall();
    std::move(callback).Run(MakeResult(Error::kCrypto));
    return;
  }
  crypto::SecureZeroBuffer(kek_);
  kek_ = std::move(*kek);
  ZeroString(refresh_token_);
  ZeroString(access_token_);
  email_ = std::move(email);
  device_id_ = *device;
  access_token_ = *access;
  refresh_token_ = *refresh;
  access_token_expiry_ = base::TimeTicks::Now() + kAccessTokenLifetime;
  account_id_ = SubjectOf(access_token_);
  if (!SaveState()) {
    ClearState(Status::kSignedOut);
    EndAuthCall();
    std::move(callback).Run(MakeResult(Error::kStorage));
    return;
  }
  status_ = Status::kSignedIn;
  EndAuthCall();
  std::move(callback).Run(MakeResult(Error::kNone));
}

void EgAccountService::Logout() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!device_id_.empty() && !access_token_.empty() &&
      base::TimeTicks::Now() < access_token_expiry_) {
    // Best effort: revoke this device's tokens on the server too. Nothing
    // waits for it; logging out here must never depend on the network.
    VaultRequest request;
    request.method = "DELETE";
    request.path = "/v1/devices/" + device_id_;
    Send(nullptr, std::move(request), access_token_, base::DoNothing());
  }
  ClearState(Status::kSignedOut);
}

void EgAccountService::ChangePassphrase(const std::string& current_passphrase,
                                        const std::string& new_passphrase,
                                        DoneCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (current_passphrase.empty() || !IsPassphraseLongEnough(new_passphrase)) {
    std::move(callback).Run(MakeResult(Error::kInvalidInput));
    return;
  }
  if (!IsSignedIn()) {
    std::move(callback).Run(MakeResult(Error::kNotSignedIn));
    return;
  }
  if (!BeginAuthCall()) {
    std::move(callback).Run(RefusedResult());
    return;
  }
  base::DictValue body;
  body.Set("email", email_);
  SendJson(
      "POST", "/v1/auth/prelogin", ToJson(body), /*authorized=*/false,
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, SecretString current,
             SecretString next, DoneCallback callback, HttpResponse response) {
            if (!self) {
              return;
            }
            Result result = ResultFor(response);
            std::optional<base::DictValue> dict =
                result.ok() ? ParseDict(response) : std::nullopt;
            std::optional<std::vector<uint8_t>> salt =
                dict ? FindBytes(*dict, "kdf_salt") : std::nullopt;
            const base::DictValue* params_dict =
                dict ? dict->FindDict("kdf_params") : nullptr;
            std::optional<KdfParams> params =
                params_dict ? ParseKdfParams(*params_dict) : std::nullopt;
            if (!salt || salt->size() != kKdfSaltBytes || !params) {
              self->EndAuthCall();
              std::move(callback).Run(result.ok() ? MakeResult(Error::kServer)
                                                  : result);
              return;
            }
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, kKdfTaskTraits,
                base::BindOnce(&MakeRewrapKeys, std::move(current),
                               std::move(*salt), *params, std::move(next)),
                base::BindOnce(
                    [](base::WeakPtr<EgAccountService> self,
                       DoneCallback callback,
                       std::unique_ptr<RewrapKeys> keys) {
                      if (!self) {
                        return;
                      }
                      std::vector<uint8_t> wrapped =
                          keys && !self->kek_.empty()
                              ? WrapKey(keys->next->keys->wrapping_key,
                                        self->kek_, kKekPurpose)
                              : std::vector<uint8_t>();
                      if (wrapped.empty()) {
                        self->EndAuthCall();
                        std::move(callback).Run(MakeResult(Error::kCrypto));
                        return;
                      }
                      base::DictValue body;
                      body.Set("login_key",
                               base::Base64Encode(keys->current->login_key));
                      body.Set("new_login_key",
                               base::Base64Encode(keys->next->keys->login_key));
                      body.Set("new_kdf_salt",
                               base::Base64Encode(keys->next->salt));
                      body.Set("new_kdf_params", DefaultKdfParams());
                      body.Set("new_wrapped_data_key",
                               base::Base64Encode(wrapped));
                      self->SendJson(
                          "POST", "/v1/auth/rewrap", ToJson(body),
                          /*authorized=*/true,
                          base::BindOnce(
                              [](base::WeakPtr<EgAccountService> self,
                                 DoneCallback callback,
                                 HttpResponse response) {
                                if (self) {
                                  self->EndAuthCall();
                                }
                                std::move(callback).Run(ResultFor(response));
                              },
                              self, std::move(callback)));
                    },
                    self, std::move(callback)));
          },
          weak_ptr_factory_.GetWeakPtr(), SecretString(current_passphrase),
          SecretString(new_passphrase),
          std::move(callback)));
}

void EgAccountService::Recover(const std::string& email,
                               const std::string& recovery_words,
                               const std::string& new_passphrase,
                               const std::string& device_name,
                               DoneCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::string normalized = NormalizeEmail(email);
  std::optional<std::vector<uint8_t>> secret =
      ParseRecoveryWords(recovery_words);
  if (!ValidEmail(normalized) || !secret ||
      !IsPassphraseLongEnough(new_passphrase)) {
    if (secret) {
      crypto::SecureZeroBuffer(*secret);
    }
    std::move(callback).Run(MakeResult(Error::kInvalidInput));
    return;
  }
  std::unique_ptr<DerivedKeys> recovery = DeriveFromRecoverySecret(*secret);
  crypto::SecureZeroBuffer(*secret);
  if (!recovery) {
    std::move(callback).Run(MakeResult(Error::kCrypto));
    return;
  }
  if (!BeginAuthCall()) {
    std::move(callback).Run(RefusedResult());
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kKdfTaskTraits,
      base::BindOnce(&MakeNewKeys, SecretString(new_passphrase)),
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, std::string email,
             std::string device_name, std::unique_ptr<DerivedKeys> recovery,
             DoneCallback callback, std::unique_ptr<NewKeys> next) {
            if (!self) {
              return;
            }
            std::vector<uint8_t> wrapped =
                next ? WrapKey(next->keys->wrapping_key, recovery->kek,
                               kKekPurpose)
                     : std::vector<uint8_t>();
            if (wrapped.empty()) {
              self->EndAuthCall();
              std::move(callback).Run(MakeResult(Error::kCrypto));
              return;
            }
            base::DictValue body;
            body.Set("email", email);
            body.Set("recovery_login_key",
                     base::Base64Encode(recovery->login_key));
            body.Set("new_login_key", base::Base64Encode(next->keys->login_key));
            body.Set("new_kdf_salt", base::Base64Encode(next->salt));
            body.Set("new_kdf_params", DefaultKdfParams());
            body.Set("new_wrapped_data_key", base::Base64Encode(wrapped));
            EgAccountService* service = self.get();
            service->SendJson(
                "POST", "/v1/auth/recover", ToJson(body), /*authorized=*/false,
                base::BindOnce(
                    [](base::WeakPtr<EgAccountService> self, std::string email,
                       std::string device_name, DoneCallback callback,
                       std::unique_ptr<NewKeys> next, HttpResponse response) {
                      if (!self) {
                        return;
                      }
                      Result result = ResultFor(response);
                      if (!result.ok()) {
                        self->EndAuthCall();
                        std::move(callback).Run(result);
                        return;
                      }
                      // Recover revoked every token family; log in with the
                      // new passphrase's keys.
                      self->LoginWithKeys(std::move(email),
                                          std::move(next->keys),
                                          std::move(device_name),
                                          std::move(callback));
                    },
                    self, std::move(email), std::move(device_name),
                    std::move(callback), std::move(next)));
          },
          weak_ptr_factory_.GetWeakPtr(), normalized, DeviceName(device_name),
          std::move(recovery), std::move(callback)));
}

void EgAccountService::ListDevices(DevicesCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsSignedIn()) {
    std::move(callback).Run(MakeResult(Error::kNotSignedIn), {});
    return;
  }
  VaultRequest request;
  request.method = "GET";
  request.path = "/v1/devices";
  request.max_response_bytes = kMaxJsonResponseBytes;
  SendAuthorized(
      this, std::move(request), /*retried=*/false,
      base::BindOnce(
          [](DevicesCallback callback, HttpResponse response) {
            Result result = ResultFor(response);
            std::optional<base::ListValue> list =
                result.ok() ? base::JSONReader::ReadList(response.body,
                                                         base::JSON_PARSE_RFC)
                            : std::nullopt;
            if (!list) {
              std::move(callback).Run(
                  result.ok() ? MakeResult(Error::kServer) : result, {});
              return;
            }
            std::vector<Device> devices;
            for (const base::Value& item : *list) {
              const base::DictValue* dict = item.GetIfDict();
              const std::string* id = dict ? dict->FindString("id") : nullptr;
              if (!id) {
                continue;
              }
              Device device;
              device.id = *id;
              if (const std::string* name = dict->FindString("name")) {
                device.name = *name;
              }
              if (const std::string* platform = dict->FindString("platform")) {
                device.platform = *platform;
              }
              device.last_seen = base::Time::FromSecondsSinceUnixEpoch(
                  dict->FindDouble("last_seen").value_or(0));
              device.current = dict->FindBool("current").value_or(false);
              devices.push_back(std::move(device));
            }
            std::move(callback).Run(result, std::move(devices));
          },
          std::move(callback)));
}

void EgAccountService::RevokeDevice(const std::string& device_id,
                                    DoneCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsSignedIn()) {
    std::move(callback).Run(MakeResult(Error::kNotSignedIn));
    return;
  }
  // Device ids are server uuids; anything else could change the path.
  if (device_id.empty() || device_id.size() > 64 ||
      !std::ranges::all_of(device_id, [](char c) {
        return base::IsAsciiAlphaNumeric(c) || c == '-';
      })) {
    std::move(callback).Run(MakeResult(Error::kInvalidInput));
    return;
  }
  VaultRequest request;
  request.method = "DELETE";
  request.path = "/v1/devices/" + device_id;
  SendAuthorized(this, std::move(request), /*retried=*/false,
                 base::BindOnce(
                     [](base::WeakPtr<EgAccountService> self,
                        std::string device_id, DoneCallback callback,
                        HttpResponse response) {
                       Result result = ResultFor(response);
                       if (result.ok() && self && device_id == self->device_id_) {
                         // This PC was revoked: its tokens are gone.
                         self->ClearState(Status::kSignedOut);
                       }
                       std::move(callback).Run(result);
                     },
                     weak_ptr_factory_.GetWeakPtr(), device_id,
                     std::move(callback)));
}

void EgAccountService::DeleteAccount(const std::string& passphrase,
                                     DoneCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (passphrase.empty()) {
    std::move(callback).Run(MakeResult(Error::kInvalidInput));
    return;
  }
  if (!IsSignedIn()) {
    std::move(callback).Run(MakeResult(Error::kNotSignedIn));
    return;
  }
  if (!BeginAuthCall()) {
    std::move(callback).Run(RefusedResult());
    return;
  }
  base::DictValue body;
  body.Set("email", email_);
  SendJson(
      "POST", "/v1/auth/prelogin", ToJson(body), /*authorized=*/false,
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, SecretString passphrase,
             DoneCallback callback, HttpResponse response) {
            if (!self) {
              return;
            }
            Result result = ResultFor(response);
            std::optional<base::DictValue> dict =
                result.ok() ? ParseDict(response) : std::nullopt;
            std::optional<std::vector<uint8_t>> salt =
                dict ? FindBytes(*dict, "kdf_salt") : std::nullopt;
            const base::DictValue* params_dict =
                dict ? dict->FindDict("kdf_params") : nullptr;
            std::optional<KdfParams> params =
                params_dict ? ParseKdfParams(*params_dict) : std::nullopt;
            if (!salt || salt->size() != kKdfSaltBytes || !params) {
              self->EndAuthCall();
              std::move(callback).Run(result.ok() ? MakeResult(Error::kServer)
                                                  : result);
              return;
            }
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, kKdfTaskTraits,
                base::BindOnce(&DeriveOffThread, std::move(passphrase),
                               std::move(*salt), *params),
                base::BindOnce(
                    [](base::WeakPtr<EgAccountService> self,
                       DoneCallback callback,
                       std::unique_ptr<DerivedKeys> keys) {
                      if (!self) {
                        return;
                      }
                      if (!keys) {
                        self->EndAuthCall();
                        std::move(callback).Run(MakeResult(Error::kCrypto));
                        return;
                      }
                      base::DictValue body;
                      body.Set("login_key", base::Base64Encode(keys->login_key));
                      VaultRequest request;
                      request.method = "DELETE";
                      request.path = "/v1/account";
                      request.body = ToJson(body);
                      request.content_type = "application/json";
                      self->SendAuthorized(
                          self.get(), std::move(request), /*retried=*/false,
                          base::BindOnce(
                              [](base::WeakPtr<EgAccountService> self,
                                 DoneCallback callback,
                                 HttpResponse response) {
                                Result result = ResultFor(response);
                                if (self) {
                                  self->EndAuthCall();
                                  if (result.ok()) {
                                    self->ClearState(Status::kSignedOut);
                                  }
                                }
                                std::move(callback).Run(result);
                              },
                              self, std::move(callback)));
                    },
                    self, std::move(callback)));
          },
          weak_ptr_factory_.GetWeakPtr(), SecretString(passphrase),
          std::move(callback)));
}

void EgAccountService::ListVaults(VaultsCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsSignedIn()) {
    std::move(callback).Run(MakeResult(Error::kNotSignedIn), {});
    return;
  }
  VaultRequest request;
  request.method = "GET";
  request.path = "/v1/vaults";
  request.max_response_bytes = kMaxJsonResponseBytes;
  SendAuthorized(
      this, std::move(request), /*retried=*/false,
      base::BindOnce(
          [](base::WeakPtr<EgAccountService> self, VaultsCallback callback,
             HttpResponse response) {
            if (!self) {
              return;
            }
            Result result = ResultFor(response);
            std::optional<base::ListValue> list =
                result.ok() ? base::JSONReader::ReadList(response.body,
                                                         base::JSON_PARSE_RFC)
                            : std::nullopt;
            if (!list) {
              std::move(callback).Run(
                  result.ok() ? MakeResult(Error::kServer) : result, {});
              return;
            }
            std::vector<Vault> vaults;
            for (const base::Value& item : *list) {
              const base::DictValue* dict = item.GetIfDict();
              const std::string* uuid =
                  dict ? dict->FindString("uuid") : nullptr;
              const std::string* name =
                  dict ? dict->FindString("name") : nullptr;
              if (!uuid || !name) {
                continue;
              }
              Vault vault;
              vault.uuid = *uuid;
              vault.name = self->OpenVaultName(*uuid, *name);
              vault.created_at = base::Time::FromSecondsSinceUnixEpoch(
                  dict->FindDouble("created_at").value_or(0));
              vaults.push_back(std::move(vault));
            }
            std::move(callback).Run(result, std::move(vaults));
          },
          weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void EgAccountService::SendVaultRequest(const void* owner,
                                        VaultRequest request,
                                        HttpCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!IsSignedIn()) {
    HttpResponse response;
    response.status = 401;
    std::move(callback).Run(std::move(response));
    return;
  }
  SendAuthorized(owner, std::move(request), /*retried=*/false,
                 std::move(callback));
}

void EgAccountService::CancelRequests(const void* owner) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Dropping a loader cancels it; its callback never runs (the host answers
  // its own callers with kAborted).
  std::erase_if(pending_,
                [owner](const Pending& pending) {
                  return pending.owner == reinterpret_cast<uintptr_t>(owner);
                });
}

std::optional<std::vector<uint8_t>> EgAccountService::WrapVaultKey(
    const std::string& vault_uuid,
    const std::vector<uint8_t>& vault_key) const {
  if (kek_.empty()) {
    return std::nullopt;
  }
  std::vector<uint8_t> envelope =
      WrapKey(kek_, vault_key, kVaultKeyPurposePrefix + vault_uuid);
  if (envelope.empty()) {
    return std::nullopt;
  }
  return envelope;
}

std::optional<std::vector<uint8_t>> EgAccountService::UnwrapVaultKey(
    const std::string& vault_uuid,
    const std::vector<uint8_t>& envelope) const {
  if (kek_.empty()) {
    return std::nullopt;
  }
  return UnwrapKey(kek_, envelope, kVaultKeyPurposePrefix + vault_uuid);
}

std::string EgAccountService::SealVaultName(const std::string& vault_uuid,
                                           const std::string& name) const {
  // 4 * ceil((1 + 24 + n + 16) / 3) <= 128 bytes  =>  n <= 55.
  constexpr size_t kMaxSealedNameBytes = 55;
  std::string plain;
  base::TruncateUTF8ToByteSize(name, kMaxSealedNameBytes, &plain);
  if (kek_.empty() || plain.empty()) {
    return kGenericVaultName;
  }
  std::vector<uint8_t> sealed = WrapKey(kek_, base::as_byte_span(plain),
                                        kVaultNamePurposePrefix + vault_uuid);
  return sealed.empty() ? std::string(kGenericVaultName)
                        : base::Base64Encode(sealed);
}

std::string EgAccountService::OpenVaultName(const std::string& vault_uuid,
                                           const std::string& sealed) const {
  std::optional<std::vector<uint8_t>> envelope = base::Base64Decode(sealed);
  if (kek_.empty() || !envelope) {
    return kGenericVaultName;
  }
  std::optional<std::vector<uint8_t>> plain =
      UnwrapKey(kek_, *envelope, kVaultNamePurposePrefix + vault_uuid);
  if (!plain || plain->empty()) {
    return kGenericVaultName;
  }
  std::string name(base::as_string_view(*plain));
  return base::IsStringUTF8(name) ? name : std::string(kGenericVaultName);
}

void EgAccountService::SetRestoring(bool restoring) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (restoring_ != restoring) {
    restoring_ = restoring;
    NotifyChanged();
  }
}

void EgAccountService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void EgAccountService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void EgAccountService::Send(const void* owner,
                            VaultRequest request,
                            const std::string& access_token,
                            HttpCallback callback) {
  const GURL url = Endpoint(request.path);
  if (!url.is_valid()) {
    std::move(callback).Run(HttpResponse());
    return;
  }
  auto resource = std::make_unique<network::ResourceRequest>();
  resource->url = url;
  resource->method = request.method;
  resource->credentials_mode = network::mojom::CredentialsMode::kOmit;
  resource->load_flags = net::LOAD_DISABLE_CACHE;
  // Why no redirects: the Authorization header and keys must only ever go to
  // the configured server.
  resource->redirect_mode = network::mojom::RedirectMode::kError;
  if (!access_token.empty()) {
    resource->headers.SetHeader("Authorization", "Bearer " + access_token);
  }
  for (const auto& [name, value] : request.headers) {
    resource->headers.SetHeader(name, value);
  }
  auto loader = network::SimpleURLLoader::Create(std::move(resource),
                                                 kTrafficAnnotation);
  loader->SetTimeoutDuration(kRequestTimeout);
  // Why: 4xx answers carry the JSON error and Retry-After the caller needs.
  loader->SetAllowHttpErrorResults(true);
  if (request.method == "POST" || request.method == "PUT" ||
      !request.body.empty()) {
    loader->AttachStringForUpload(std::move(request.body),
                                  request.content_type.empty()
                                      ? std::string("application/octet-stream")
                                      : request.content_type);
  }
  pending_.push_back(Pending());
  auto it = std::prev(pending_.end());
  it->owner = reinterpret_cast<uintptr_t>(owner);
  it->callback = std::move(callback);
  it->loader = std::move(loader);
  auto done = base::BindOnce(&EgAccountService::OnSent,
                             weak_ptr_factory_.GetWeakPtr(), it,
                             request.max_response_bytes);
  if (request.max_response_bytes <=
      network::SimpleURLLoader::kMaxBoundedStringDownloadSize) {
    it->loader->DownloadToString(url_loader_factory_.get(), std::move(done),
                                 request.max_response_bytes);
  } else {
    // Objects reach 16 MiB, above the bounded download's 5 MiB cap: stream
    // with a running byte cap instead (never an unbounded download).
    it->reader = std::make_unique<BoundedBodyReader>(
        request.max_response_bytes, std::move(done));
    it->loader->DownloadAsStream(url_loader_factory_.get(), it->reader.get());
  }
}

void EgAccountService::OnSent(std::list<Pending>::iterator it,
                              size_t max_response_bytes,
                              std::optional<std::string> body) {
  HttpCallback callback = std::move(it->callback);
  std::unique_ptr<network::SimpleURLLoader> loader = std::move(it->loader);
  // Why kept until the end: OnSent() may run inside the reader's own call.
  std::unique_ptr<BoundedBodyReader> reader = std::move(it->reader);
  pending_.erase(it);

  HttpResponse response;
  response.net_error = loader->NetError();
  const network::mojom::URLResponseHead* head = loader->ResponseInfo();
  if (head && head->headers) {
    response.status = head->headers->response_code();
    response.etag = Unquote(
        head->headers->GetNormalizedHeader("ETag").value_or(std::string()));
    response.retry_after = RetryAfter(*head->headers);
  }
  if (body && body->size() <= max_response_bytes) {
    response.body = std::move(*body);
  } else {
    // No complete body (network error, or more than the caller allowed):
    // treat as no answer, never as an empty body.
    response.status = 0;
    if (response.net_error == net::OK) {
      response.net_error = net::ERR_FILE_TOO_BIG;
    }
  }
  if (response.net_error != net::OK && response.status == 0) {
    VLOG(1) << "EG sync: request failed, net error " << response.net_error;
  }
  std::move(callback).Run(std::move(response));
}

void EgAccountService::SendJson(const std::string& method,
                                const std::string& path,
                                std::string json,
                                bool authorized,
                                HttpCallback callback) {
  VaultRequest request;
  request.method = method;
  request.path = path;
  request.body = std::move(json);
  request.content_type = "application/json";
  request.max_response_bytes = kMaxJsonResponseBytes;
  if (authorized) {
    SendAuthorized(this, std::move(request), /*retried=*/false,
                   std::move(callback));
  } else {
    Send(nullptr, std::move(request), std::string(), std::move(callback));
  }
}

void EgAccountService::WithAccessToken(TokenCallback callback) {
  if (!access_token_.empty() &&
      base::TimeTicks::Now() < access_token_expiry_) {
    std::move(callback).Run(HttpResponse());
    return;
  }
  if (refresh_token_.empty()) {
    HttpResponse refused;
    refused.status = 401;
    std::move(callback).Run(std::move(refused));
    return;
  }
  waiting_for_token_.push_back(std::move(callback));
  if (!refreshing_) {
    RefreshAccessToken();
  }
}

void EgAccountService::RefreshAccessToken() {
  refreshing_ = true;
  base::DictValue body;
  body.Set("refresh_token", refresh_token_);
  SendJson("POST", "/v1/auth/refresh", ToJson(body), /*authorized=*/false,
           base::BindOnce(&EgAccountService::OnRefreshed,
                          weak_ptr_factory_.GetWeakPtr()));
}

void EgAccountService::OnRefreshed(HttpResponse response) {
  refreshing_ = false;
  std::optional<base::DictValue> dict =
      response.status == 200 ? ParseDict(response) : std::nullopt;
  const std::string* access = dict ? dict->FindString("access_token") : nullptr;
  const std::string* refresh =
      dict ? dict->FindString("refresh_token") : nullptr;
  // What the waiting requests get: empty (status 0, net_error 0) = go on;
  // otherwise the refresh's own failure, so a PC that is offline shows
  // "offline" and only a refused token shows "log in again".
  HttpResponse outcome;
  if (access && refresh) {
    ZeroString(access_token_);
    ZeroString(refresh_token_);
    access_token_ = *access;
    refresh_token_ = *refresh;
    access_token_expiry_ = base::TimeTicks::Now() + kAccessTokenLifetime;
    // Why save at once: the old refresh token is now used, and sending it
    // again (after a restart) would revoke the whole family.
    if (!SaveState()) {
      LOG(ERROR) << "EG sync: could not save the new refresh token";
    }
  } else {
    outcome.net_error = response.net_error;
    outcome.aborted = response.aborted;
    outcome.retry_after = response.retry_after;
    // A 200 without tokens is a broken server answer (502, not 401).
    outcome.status = response.status == 200 ? 502 : response.status;
    if (outcome.status == 0 && outcome.net_error == 0) {
      outcome.net_error = net::ERR_FAILED;
    }
    if (response.status == 401) {
      // Revoked (passphrase changed, device removed, token reused).
      ClearState(Status::kNeedsLogin);
    }
  }
  std::vector<TokenCallback> waiting;
  waiting.swap(waiting_for_token_);
  for (auto& callback : waiting) {
    std::move(callback).Run(outcome);
  }
}

void EgAccountService::SendAuthorized(const void* owner,
                                      VaultRequest request,
                                      bool retried,
                                      HttpCallback callback) {
  WithAccessToken(base::BindOnce(
      [](base::WeakPtr<EgAccountService> self, const void* owner,
         VaultRequest request, bool retried, HttpCallback callback,
         HttpResponse token_failure) {
        if (!self) {
          return;
        }
        if (token_failure.status != 0 || token_failure.net_error != 0 ||
            token_failure.aborted) {
          std::move(callback).Run(std::move(token_failure));
          return;
        }
        VaultRequest copy = request;
        self->Send(
            owner, std::move(copy), self->access_token_,
            base::BindOnce(
                [](base::WeakPtr<EgAccountService> self, const void* owner,
                   VaultRequest request, bool retried, HttpCallback callback,
                   HttpResponse response) {
                  if (response.status == 401 && !retried && self) {
                    // The access token may have expired early or been
                    // revoked: renew it once and try again.
                    ZeroString(self->access_token_);
                    self->SendAuthorized(owner, std::move(request),
                                         /*retried=*/true, std::move(callback));
                    return;
                  }
                  std::move(callback).Run(std::move(response));
                },
                self, owner, std::move(request), retried, std::move(callback)));
      },
      weak_ptr_factory_.GetWeakPtr(), owner, std::move(request), retried,
      std::move(callback)));
}

bool EgAccountService::SaveState() {
  if (!encryptor_ || !local_state_->FindPreference(pn::kSyncState)) {
    return false;
  }
  // Why a named copy: EncryptString takes a string; wipe it at once.
  std::string kek_copy(base::as_string_view(kek_));
  std::optional<std::vector<uint8_t>> kek = encryptor_->EncryptString(kek_copy);
  ZeroString(kek_copy);
  std::optional<std::vector<uint8_t>> refresh =
      encryptor_->EncryptString(refresh_token_);
  if (!kek || !refresh) {
    return false;
  }
  base::DictValue state;
  state.Set(kStateEmail, email_);
  state.Set(pn::kSyncStateAccountId, account_id_);
  state.Set(pn::kSyncStateDeviceId, device_id_);
  state.Set(pn::kSyncStateWrappedKek, base::Base64Encode(*kek));
  state.Set(pn::kSyncStateRefreshToken, base::Base64Encode(*refresh));
  local_state_->SetDict(pn::kSyncState, std::move(state));
  return true;
}

void EgAccountService::ClearState(Status status) {
  crypto::SecureZeroBuffer(kek_);
  kek_.clear();
  ZeroString(refresh_token_);
  ZeroString(access_token_);
  account_id_.clear();
  device_id_.clear();
  if (local_state_->FindPreference(pn::kSyncState)) {
    base::DictValue state;
    // The email stays so "log in again" can fill it in.
    if (status == Status::kNeedsLogin && !email_.empty()) {
      state.Set(kStateEmail, email_);
    }
    local_state_->SetDict(pn::kSyncState, std::move(state));
  }
  if (status != Status::kNeedsLogin) {
    email_.clear();
  }
  SetStatus(status);
}

}  // namespace eg::sync
