// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tells chrome://eg-account whether eg-sync can be used: "not set up" when
// Local State eg.sync.server_url is empty or still the placeholder host (Q3
// domain open), "not reachable" when GET /health fails, else "ready".

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_SYNC_SERVER_PROBE_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_SYNC_SERVER_PROBE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/webui/account/eg_account.mojom.h"
#include "url/gurl.h"

class PrefService;

namespace net {
class HttpResponseHeaders;
}  // namespace net

namespace network {
class SimpleURLLoader;
}  // namespace network

namespace eg::account {

// The eg-sync origin from `local_state`, or an empty GURL when the pref is
// empty, not https, or the placeholder default. Pure, so it is unit tested.
GURL GetConfiguredServerOrigin(const PrefService& local_state);
GURL ServerOriginFromPrefValue(const std::string& value);

class EgSyncServerProbe {
 public:
  using Callback = base::OnceCallback<void(eg::mojom::SyncServerState)>;

  EgSyncServerProbe();
  EgSyncServerProbe(const EgSyncServerProbe&) = delete;
  EgSyncServerProbe& operator=(const EgSyncServerProbe&) = delete;
  ~EgSyncServerProbe();

  // One GET <origin>/health with a 5 s timeout and no retry (rule R7; the
  // page's "Try again" button is the retry). A Check() while one is running
  // waits for that one's answer, so every callback runs exactly once (Mojo
  // reply callbacks must never be dropped).
  void Check(Callback callback);

 private:
  void OnDone(scoped_refptr<net::HttpResponseHeaders> headers);
  void Finish(eg::mojom::SyncServerState state);

  std::vector<Callback> waiting_;

  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<EgSyncServerProbe> weak_factory_{this};
};

}  // namespace eg::account

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_SYNC_SERVER_PROBE_H_
