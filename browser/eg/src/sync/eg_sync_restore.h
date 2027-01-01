// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon profile restore (P4-12): after a login on a new PC, makes one local
// profile for every vault on the account that no profile here has, and gives
// it the vault's uuid as its eg_profile_id. Each new profile's provider host
// then connects to that vault and sync brings its data back.

#ifndef CHROME_BROWSER_EG_SYNC_EG_SYNC_RESTORE_H_
#define CHROME_BROWSER_EG_SYNC_EG_SYNC_RESTORE_H_

#include "base/functional/callback_forward.h"
#include "chrome/browser/eg/sync/eg_account_service.h"

namespace eg::sync {

// `restored`: how many profiles were made. The account page (lane 16) calls
// this right after a successful Login().
using RestoreCallback =
    base::OnceCallback<void(EgAccountService::Result result, int restored)>;
void RestoreMissingProfiles(RestoreCallback callback);

}  // namespace eg::sync

#endif  // CHROME_BROWSER_EG_SYNC_EG_SYNC_RESTORE_H_
