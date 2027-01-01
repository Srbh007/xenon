// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/eg_sync_server_probe.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/url_constants.h"

namespace eg::account {

namespace {

// Rule R7: every external call has a timeout.
constexpr base::TimeDelta kHealthTimeout = base::Seconds(5);

constexpr net::NetworkTrafficAnnotationTag kHealthAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_sync_health", R"(
        semantics {
          sender: "Xenon account page"
          description:
            "Checks that the user's eg-sync server answers before the "
            "account page offers to log in."
          trigger: "The user opens chrome://eg-account or presses Try again."
          data: "None. A GET of /health on the configured eg-sync origin."
          destination: OTHER
          destination_other: "The eg-sync server set in eg.sync.server_url."
        }
        policy {
          cookies_allowed: NO
          setting: "Only runs while chrome://eg-account is open."
          policy_exception_justification: "Not a Google service."
        })");

}  // namespace

GURL ServerOriginFromPrefValue(const std::string& value) {
  if (value.empty()) {
    return GURL();
  }
  GURL url(value);
  // Why compare with the default: until the Q3 domain exists, the pref holds
  // a placeholder host that must read as "not set up", not "not reachable".
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme) ||
      url.host().empty() ||
      url == GURL(eg::pref_names::kSyncServerUrlDefault)) {
    return GURL();
  }
  return url.DeprecatedGetOriginAsURL();
}

GURL GetConfiguredServerOrigin(const PrefService& local_state) {
  return ServerOriginFromPrefValue(
      local_state.GetString(eg::pref_names::kSyncServerUrl));
}

EgSyncServerProbe::EgSyncServerProbe() = default;
EgSyncServerProbe::~EgSyncServerProbe() = default;

void EgSyncServerProbe::Check(Callback callback) {
  waiting_.push_back(std::move(callback));
  if (loader_) {
    return;
  }
  const GURL origin = GetConfiguredServerOrigin(*g_browser_process->local_state());
  if (origin.is_empty()) {
    Finish(eg::mojom::SyncServerState::kNotSetUp);
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = origin.Resolve("/health");
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  loader_ =
      network::SimpleURLLoader::Create(std::move(request), kHealthAnnotation);
  loader_->SetTimeoutDuration(kHealthTimeout);
  loader_->DownloadHeadersOnly(
      g_browser_process->shared_url_loader_factory().get(),
      base::BindOnce(&EgSyncServerProbe::OnDone, weak_factory_.GetWeakPtr()));
}

void EgSyncServerProbe::OnDone(
    scoped_refptr<net::HttpResponseHeaders> headers) {
  loader_.reset();
  // Why 200 only: /health answers 503 {status: "degraded"} when its database
  // is down, and then logging in would fail anyway.
  Finish(headers && headers->response_code() == 200
             ? eg::mojom::SyncServerState::kReady
             : eg::mojom::SyncServerState::kUnreachable);
}

void EgSyncServerProbe::Finish(eg::mojom::SyncServerState state) {
  std::vector<Callback> waiting = std::move(waiting_);
  waiting_.clear();
  for (Callback& callback : waiting) {
    std::move(callback).Run(state);
  }
}

}  // namespace eg::account
