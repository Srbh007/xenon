// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/eg_account_backend.h"

#include "base/check.h"

namespace eg::account {

namespace {

// Why a plain pointer: EgAccountService owns itself (browser-wide) and
// clears this before it is destroyed; every use is on the UI thread.
EgAccountBackend* g_backend = nullptr;

}  // namespace

// static
EgAccountBackend* EgAccountBackend::GetInstance() {
  return g_backend;
}

// static
void EgAccountBackend::SetInstance(EgAccountBackend* backend) {
  // Why: two services registering means one would be used after free.
  CHECK(!backend || !g_backend);
  g_backend = backend;
}

}  // namespace eg::account
