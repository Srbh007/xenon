// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/sync/eg_account_backend_adapter.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"

namespace eg::sync {

namespace {

// Why one fixed name, not the computer name: the host name can identify the
// owner, and the server needs no more than a label for the devices list.
constexpr char kDeviceName[] = "Xenon on Windows";

}  // namespace

// static
void EgAccountBackendAdapter::CreateFor(EgAccountService& service) {
  // Why never destroyed: the service it wraps is a never-destroyed
  // singleton too, and the page may ask for it until the process ends.
  static base::NoDestructor<std::unique_ptr<EgAccountBackendAdapter>> adapter;
  if (*adapter) {
    return;
  }
  *adapter = std::make_unique<EgAccountBackendAdapter>(service);
  account::EgAccountBackend::SetInstance(adapter->get());
}

EgAccountBackendAdapter::EgAccountBackendAdapter(EgAccountService& service)
    : service_(service) {
  observation_.Observe(&service);
}

EgAccountBackendAdapter::~EgAccountBackendAdapter() {
  account::EgAccountBackend::SetInstance(nullptr);
}

// static
account::AccountCallResult EgAccountBackendAdapter::ToCallResult(
    EgAccountService::Error error) {
  using Error = EgAccountService::Error;
  using Call = account::AccountCallResult;
  switch (error) {
    case Error::kNone:
      return Call::kOk;
    case Error::kNotConfigured:
      return Call::kServerNotSetUp;
    case Error::kNetwork:
    case Error::kServerBusy:
      return Call::kUnreachable;
    case Error::kBadLogin:
      return Call::kWrongCredentials;
    case Error::kRateLimited:
      return Call::kRateLimited;
    case Error::kBadInvite:
      return Call::kBadInvite;
    case Error::kNotReady:
    case Error::kNotSignedIn:
    case Error::kInvalidInput:
    case Error::kServer:
    case Error::kCrypto:
    case Error::kStorage:
      return Call::kFailed;
  }
  return Call::kFailed;
}

bool EgAccountBackendAdapter::IsSignedIn() const {
  return service_->IsSignedIn();
}

std::string EgAccountBackendAdapter::GetEmail() const {
  return service_->IsSignedIn() ? service_->GetAccountInfo().email
                                : std::string();
}

void EgAccountBackendAdapter::LogIn(const std::string& email,
                                    const std::string& passphrase,
                                    ResultCallback callback) {
  service_->Login(email, passphrase, kDeviceName,
                  base::BindOnce(
                      [](ResultCallback callback,
                         EgAccountService::Result result) {
                        std::move(callback).Run(ToCallResult(result.error));
                      },
                      std::move(callback)));
}

void EgAccountBackendAdapter::Register(const std::string& email,
                                       const std::string& invite,
                                       const std::string& passphrase,
                                       RegisterCallback callback) {
  service_->Register(
      email, invite, passphrase, kDeviceName,
      base::BindOnce(
          [](RegisterCallback callback, EgAccountService::Result result,
             std::vector<std::string> recovery_words) {
            std::move(callback).Run(ToCallResult(result.error),
                                    std::move(recovery_words));
          },
          std::move(callback)));
}

void EgAccountBackendAdapter::Recover(const std::string& email,
                                      const std::string& recovery_key,
                                      const std::string& new_passphrase,
                                      ResultCallback callback) {
  service_->Recover(email, recovery_key, new_passphrase, kDeviceName,
                    base::BindOnce(
                        [](ResultCallback callback,
                           EgAccountService::Result result) {
                          std::move(callback).Run(
                              ToCallResult(result.error));
                        },
                        std::move(callback)));
}

void EgAccountBackendAdapter::LogOut(base::OnceClosure callback) {
  service_->Logout();
  // Why posted: callers expect an answer after they return, as with the
  // other calls.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, std::move(callback));
}

void EgAccountBackendAdapter::GetDevices(DevicesCallback callback) {
  service_->ListDevices(base::BindOnce(
      [](DevicesCallback callback, EgAccountService::Result result,
         std::vector<EgAccountService::Device> devices) {
        std::vector<account::AccountDeviceInfo> out;
        out.reserve(devices.size());
        for (EgAccountService::Device& device : devices) {
          account::AccountDeviceInfo info;
          info.id = std::move(device.id);
          info.name = std::move(device.name);
          info.platform = std::move(device.platform);
          info.last_seen = device.last_seen;
          info.current = device.current;
          out.push_back(std::move(info));
        }
        std::move(callback).Run(ToCallResult(result.error), std::move(out));
      },
      std::move(callback)));
}

void EgAccountBackendAdapter::RevokeDevice(const std::string& device_id,
                                           ResultCallback callback) {
  service_->RevokeDevice(
      device_id, base::BindOnce(
                     [](ResultCallback callback,
                        EgAccountService::Result result) {
                       std::move(callback).Run(ToCallResult(result.error));
                     },
                     std::move(callback)));
}

void EgAccountBackendAdapter::AddObserver(
    account::EgAccountBackend::Observer* observer) {
  observers_.AddObserver(observer);
}

void EgAccountBackendAdapter::RemoveObserver(
    account::EgAccountBackend::Observer* observer) {
  observers_.RemoveObserver(observer);
}

void EgAccountBackendAdapter::OnAccountChanged() {
  for (account::EgAccountBackend::Observer& observer : observers_) {
    observer.OnAccountStateChanged();
  }
}

}  // namespace eg::sync
