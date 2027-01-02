// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon EG account (P4-11): one browser-wide login to our eg-sync server
// (architecture section 5.2) that every profile's sync shares. It derives the
// keys on the PC (Argon2id + HKDF, eg_sync_crypto.h), keeps the account KEK
// and the refresh token only OSCrypt-encrypted in Local State eg.sync.state,
// and answers the vault requests of every profile's EgSyncProviderHost.
// The server only ever sees login keys, wrapped keys and ciphertext.

#ifndef CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_SERVICE_H_
#define CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_SERVICE_H_

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "url/gurl.h"

class PrefService;

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace os_crypt_async {
class Encryptor;
class OSCryptAsync;
}  // namespace os_crypt_async

namespace eg::sync {

struct DerivedKeys;
class SecretString;

class EgAccountService {
 public:
  // What the account page shows (lane 16, chrome://eg-account).
  enum class Status {
    // eg.sync.server_url is unset, not https, or still the placeholder:
    // the page says sync is not set up yet (P4-10 deploys the server).
    kNotConfigured,
    // OSCrypt and Local State are still being read at startup.
    kLoading,
    kSignedOut,
    // A login, register or recover call is running.
    kBusy,
    kSignedIn,
    // The server refused the refresh token (passphrase changed or device
    // revoked elsewhere): the user must log in again.
    kNeedsLogin,
  };

  enum class Error {
    kNone,
    kNotConfigured,
    kNotReady,      // still loading, or another account call is running
    kNotSignedIn,
    kInvalidInput,  // bad email, empty passphrase, mistyped recovery words
    kBadLogin,      // wrong email, passphrase or recovery key (401)
    kBadInvite,     // 403 on register
    kRateLimited,   // 429; retry_after says when
    kServerBusy,    // 503
    kNetwork,       // no answer, timeout
    kServer,        // any other unexpected answer
    kCrypto,        // a key could not be derived, wrapped or unwrapped
    kStorage,       // OSCrypt could not protect the keys on this PC
  };

  struct AccountInfo {
    AccountInfo();
    AccountInfo(const AccountInfo&);
    AccountInfo& operator=(const AccountInfo&);
    ~AccountInfo();

    Status status = Status::kLoading;
    std::string email;
    std::string account_id;
    std::string device_id;
    GURL server_url;
  };

  struct Device {
    Device();
    Device(const Device&);
    Device& operator=(const Device&);
    ~Device();

    std::string id;
    std::string name;
    std::string platform;
    base::Time last_seen;
    bool current = false;
  };

  struct Vault {
    Vault();
    Vault(const Vault&);
    Vault& operator=(const Vault&);
    ~Vault();

    std::string uuid;  // = the eg_profile_id of the profile it belongs to
    std::string name;
    base::Time created_at;
  };

  // A finished call. `retry_after` is set with kRateLimited and kServerBusy.
  struct Result {
    Error error = Error::kNone;
    std::optional<base::TimeDelta> retry_after;
    bool ok() const { return error == Error::kNone; }
  };

  using DoneCallback = base::OnceCallback<void(Result)>;
  // `recovery_words`: the 24-word recovery key, shown once, never stored.
  using RegisterCallback =
      base::OnceCallback<void(Result, std::vector<std::string> recovery_words)>;
  using DevicesCallback =
      base::OnceCallback<void(Result, std::vector<Device> devices)>;
  using VaultsCallback =
      base::OnceCallback<void(Result, std::vector<Vault> vaults)>;

  class Observer : public base::CheckedObserver {
   public:
    // Status, email or device changed. The account page and every
    // profile's provider host listen.
    virtual void OnAccountChanged() {}
  };

  // One raw HTTP answer from eg-sync, for the provider hosts.
  struct HttpResponse {
    HttpResponse();
    HttpResponse(const HttpResponse&);
    HttpResponse& operator=(const HttpResponse&);
    HttpResponse(HttpResponse&&);
    HttpResponse& operator=(HttpResponse&&);
    ~HttpResponse();

    int net_error = 0;
    int status = 0;  // 0 when no HTTP answer arrived
    std::string body;
    std::string etag;  // unquoted
    std::optional<base::TimeDelta> retry_after;
    // The request was canceled (CancelRequests or shutdown).
    bool aborted = false;
  };
  using HttpCallback = base::OnceCallback<void(HttpResponse)>;

  struct VaultRequest {
    VaultRequest();
    VaultRequest(const VaultRequest&);
    VaultRequest& operator=(const VaultRequest&);
    VaultRequest(VaultRequest&&);
    VaultRequest& operator=(VaultRequest&&);
    ~VaultRequest();

    std::string method;  // GET, POST, PUT
    std::string path;    // e.g. "/v1/vaults/<uuid>/objects/<id>"
    std::string body;
    std::string content_type;
    std::vector<std::pair<std::string, std::string>> headers;
    size_t max_response_bytes = 64 * 1024;
  };

  // Lazily created on the UI thread the first time it is asked for, once
  // g_browser_process has Local State and the system network context. Never
  // null after that (Status::kNotConfigured when no server is set).
  static EgAccountService* Get();

  EgAccountService(
      PrefService* local_state,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      os_crypt_async::OSCryptAsync* os_crypt);
  EgAccountService(const EgAccountService&) = delete;
  EgAccountService& operator=(const EgAccountService&) = delete;
  ~EgAccountService();

  AccountInfo GetAccountInfo() const;
  bool IsSignedIn() const;

  // Account calls for the eg-account page (lane 16). Each runs the
  // passphrase KDF off the UI thread. Only one runs at a time (kNotReady).
  // `device_name` is what the devices list shows, e.g. the PC name.
  void Register(const std::string& email,
                const std::string& invite,
                const std::string& passphrase,
                const std::string& device_name,
                RegisterCallback callback);
  void Login(const std::string& email,
             const std::string& passphrase,
             const std::string& device_name,
             DoneCallback callback);
  // Forgets the tokens and the KEK on this PC. Profiles already syncing keep
  // their local vault keys but pause (provider state kAuthRequired).
  void Logout();
  void ChangePassphrase(const std::string& current_passphrase,
                        const std::string& new_passphrase,
                        DoneCallback callback);
  // Sets a new passphrase from the 24 recovery words (separated by spaces),
  // then logs in with it.
  void Recover(const std::string& email,
               const std::string& recovery_words,
               const std::string& new_passphrase,
               const std::string& device_name,
               DoneCallback callback);
  void ListDevices(DevicesCallback callback);
  void RevokeDevice(const std::string& device_id, DoneCallback callback);
  // Deletes the account on the server (needs the passphrase again), then
  // logs out here.
  void DeleteAccount(const std::string& passphrase, DoneCallback callback);
  // Every vault of the account, for "profiles on your account" and restore.
  void ListVaults(VaultsCallback callback);

  // For EgSyncProviderHost. Sends `request` with the access token, refreshes
  // the token once on 401. `owner` tags the request for CancelRequests().
  void SendVaultRequest(const void* owner,
                        VaultRequest request,
                        HttpCallback callback);
  void CancelRequests(const void* owner);
  // Wrap and unwrap a profile's 32-byte vault key with the account KEK
  // (XChaCha20-Poly1305, the vault uuid bound as associated data).
  // Return nothing when not signed in or the envelope doesn't open.
  std::optional<std::vector<uint8_t>> WrapVaultKey(
      const std::string& vault_uuid,
      const std::vector<uint8_t>& vault_key) const;
  std::optional<std::vector<uint8_t>> UnwrapVaultKey(
      const std::string& vault_uuid,
      const std::vector<uint8_t>& envelope) const;

  // Vault names go to the server sealed with the KEK (base64 of a
  // WrapKey() envelope, the uuid bound), so it never sees profile names.
  // eg-sync allows 128 bytes, which fits a 55-byte name; longer names are
  // cut. Without the KEK, or for a name that doesn't open, the generic
  // kGenericVaultName is used.
  static constexpr char kGenericVaultName[] = "Profile";
  std::string SealVaultName(const std::string& vault_uuid,
                            const std::string& name) const;
  std::string OpenVaultName(const std::string& vault_uuid,
                            const std::string& sealed) const;

  // Set by RestoreMissingProfiles() while it creates profiles and gives
  // them their vault's eg_profile_id; provider hosts wait meanwhile so no
  // new profile makes a vault under its temporary id.
  bool IsRestoring() const { return restoring_; }
  void SetRestoring(bool restoring);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  struct Pending;

  void OnEncryptorReady(scoped_refptr<os_crypt_async::Encryptor> encryptor);
  GURL ServerUrl() const;
  GURL Endpoint(const std::string& path) const;
  void SetStatus(Status status);
  void NotifyChanged();
  // Starts one auth call; false if one is running or none can start.
  bool BeginAuthCall();
  // Why an auth call could not start.
  Result RefusedResult() const;
  void EndAuthCall();

  // Raw HTTP. `access_token` empty = no Authorization header.
  void Send(const void* owner,
            VaultRequest request,
            const std::string& access_token,
            HttpCallback callback);
  void OnSent(std::list<Pending>::iterator it,
              size_t max_response_bytes,
              std::optional<std::string> body);
  void SendJson(const std::string& method,
                const std::string& path,
                std::string json,
                bool authorized,
                HttpCallback callback);

  // Access token upkeep.
  // Runs `callback` with an empty HttpResponse when a fresh access token is
  // ready, or with the failed refresh's answer.
  using TokenCallback = base::OnceCallback<void(HttpResponse)>;
  void WithAccessToken(TokenCallback callback);
  void RefreshAccessToken();
  void OnRefreshed(HttpResponse response);
  void SendAuthorized(const void* owner,
                      VaultRequest request,
                      bool retried,
                      HttpCallback callback);

  // Login steps (also used after register and recover).
  void OnPrelogin(std::string email,
                  SecretString passphrase,
                  std::string device_name,
                  DoneCallback callback,
                  HttpResponse response);
  void LoginWithKeys(std::string email,
                     std::unique_ptr<DerivedKeys> keys,
                     std::string device_name,
                     DoneCallback callback);
  void OnLogin(std::string email,
               std::unique_ptr<DerivedKeys> keys,
               DoneCallback callback,
               HttpResponse response);
  bool SaveState();
  void ClearState(Status status);

  const raw_ptr<PrefService> local_state_;
  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  scoped_refptr<os_crypt_async::Encryptor> encryptor_;

  Status status_ = Status::kLoading;
  bool auth_call_running_ = false;
  bool restoring_ = false;
  std::string email_;
  std::string account_id_;
  std::string device_id_;
  // In memory only; each zeroed when replaced or cleared.
  std::vector<uint8_t> kek_;
  std::string refresh_token_;
  std::string access_token_;
  base::TimeTicks access_token_expiry_;
  bool refreshing_ = false;
  std::vector<TokenCallback> waiting_for_token_;

  std::list<Pending> pending_;
  base::ObserverList<Observer> observers_;
  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<EgAccountService> weak_ptr_factory_{this};
};

}  // namespace eg::sync

#endif  // CHROME_BROWSER_EG_SYNC_EG_ACCOUNT_SERVICE_H_
