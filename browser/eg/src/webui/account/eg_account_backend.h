// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The account calls chrome://eg-account needs (P4-14), as a small interface
// that matches the eg-sync API (docs/architecture.md section 5.2). The
// browser-wide EgAccountService (P4-11, sync/eg-account-service.patch)
// implements it and registers itself with SetInstance() when it is created,
// so the page never depends on the service target and works (showing "not
// available") in a build without it.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_BACKEND_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_BACKEND_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/time/time.h"

namespace eg::account {

// What a call ended with; maps eg-sync HTTP answers (architecture 5.2).
enum class AccountCallResult {
  kOk,
  // eg.sync.server_url not set.
  kServerNotSetUp,
  // Network error, timeout or 503 busy after the retry cap.
  kUnreachable,
  // 401.
  kWrongCredentials,
  // 429.
  kRateLimited,
  // 403 on register.
  kBadInvite,
  kFailed,
};

struct AccountDeviceInfo {
  std::string id;
  std::string name;
  std::string platform;
  base::Time last_seen;
  bool current = false;
};

class EgAccountBackend {
 public:
  using ResultCallback = base::OnceCallback<void(AccountCallResult)>;
  using RegisterCallback =
      base::OnceCallback<void(AccountCallResult,
                              std::vector<std::string> recovery_words)>;
  using DevicesCallback =
      base::OnceCallback<void(AccountCallResult,
                              std::vector<AccountDeviceInfo>)>;

  // Observers hear about sign-in and sign-out, so an open page updates
  // (rule W2: events, not polling).
  class Observer {
   public:
    virtual void OnAccountStateChanged() = 0;

   protected:
    virtual ~Observer() = default;
  };

  virtual ~EgAccountBackend() = default;

  // The registered backend, or null in a build without the account service.
  // UI thread only.
  static EgAccountBackend* GetInstance();
  // Called by EgAccountService on creation (and with null on shutdown).
  static void SetInstance(EgAccountBackend* backend);

  virtual bool IsSignedIn() const = 0;
  // The signed-in email; empty when signed out.
  virtual std::string GetEmail() const = 0;

  // prelogin -> derive keys -> login; keeps the tokens (OSCrypt).
  virtual void LogIn(const std::string& email,
                     const std::string& passphrase,
                     ResultCallback callback) = 0;
  // register with an invite; `recovery_words` are the 24 words on success.
  virtual void Register(const std::string& email,
                        const std::string& invite,
                        const std::string& passphrase,
                        RegisterCallback callback) = 0;
  // POST /v1/auth/recover with the recovery key, then a normal login.
  virtual void Recover(const std::string& email,
                       const std::string& recovery_key,
                       const std::string& new_passphrase,
                       ResultCallback callback) = 0;
  // Forgets the tokens and keys on this PC (the server keeps the data).
  virtual void LogOut(base::OnceClosure callback) = 0;
  // GET /v1/devices.
  virtual void GetDevices(DevicesCallback callback) = 0;
  // DELETE /v1/devices/{id}.
  virtual void RevokeDevice(const std::string& device_id,
                            ResultCallback callback) = 0;

  virtual void AddObserver(Observer* observer) = 0;
  virtual void RemoveObserver(Observer* observer) = 0;
};

}  // namespace eg::account

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_ACCOUNT_BACKEND_H_
