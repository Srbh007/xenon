// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters_host.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"
#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

// Runs on the thread pool: the JSON can hold a large scriptlet bundle.
std::vector<std::string> ParseExceptions(const std::string& json) {
  std::optional<EgCosmeticResources> resources = ParseCosmeticResources(json);
  return resources ? std::move(resources->exceptions)
                   : std::vector<std::string>();
}

}  // namespace

// static
void EgCosmeticFiltersHost::Bind(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver) {
  base::MakeSelfDeleting<EgCosmeticFiltersHost>(*render_frame_host,
                                                std::move(receiver));
}

EgCosmeticFiltersHost::EgCosmeticFiltersHost(
    content::RenderFrameHost& render_frame_host,
    mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver,
    base::SelfDeletingPassKey key)
    : DocumentService(render_frame_host, std::move(receiver), key) {}

EgCosmeticFiltersHost::~EgCosmeticFiltersHost() = default;

void EgCosmeticFiltersHost::GetCosmeticResources(
    GetCosmeticResourcesCallback callback) {
  EgAdblockService* service = EgAdblockService::Get();
  // Why the browser's URL: a compromised renderer must not choose which
  // site's rules (or Shields decision) it gets.
  const GURL& url = render_frame_host().GetLastCommittedURL();
  if (resources_sent_ || !service || !ShouldFilter()) {
    std::move(callback).Run(std::string());
    return;
  }
  resources_sent_ = true;
  // The service answers "" at once while the engine is loading, so this
  // synchronous call never waits behind a list compile.
  service->GetUrlCosmeticResources(
      url, base::BindOnce(&EgCosmeticFiltersHost::OnResources,
                          weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void EgCosmeticFiltersHost::OnResources(GetCosmeticResourcesCallback callback,
                                        std::string json) {
  std::move(callback).Run(json);
  if (json.empty()) {
    OnExceptionsParsed({});
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ParseExceptions, std::move(json)),
      base::BindOnce(&EgCosmeticFiltersHost::OnExceptionsParsed,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EgCosmeticFiltersHost::OnExceptionsParsed(
    std::vector<std::string> exceptions) {
  exceptions_ = std::move(exceptions);
  exceptions_ready_ = true;
  if (waiting_callback_) {
    StartGenericQuery(std::move(waiting_classes_), std::move(waiting_ids_),
                      std::move(waiting_callback_));
  }
}

void EgCosmeticFiltersHost::GetHiddenClassIdSelectors(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids,
    GetHiddenClassIdSelectorsCallback callback) {
  // Why: one batch at a time per document; an overlapping batch (which our
  // agent never sends) gets nothing.
  if (!resources_sent_ || generic_in_flight_ || waiting_callback_) {
    std::move(callback).Run(std::vector<std::string>());
    return;
  }
  std::vector<std::string> capped_classes = classes;
  std::vector<std::string> capped_ids = ids;
  CapClassIdBatch(capped_classes, capped_ids);
  if (!exceptions_ready_) {
    waiting_classes_ = std::move(capped_classes);
    waiting_ids_ = std::move(capped_ids);
    waiting_callback_ = std::move(callback);
    return;
  }
  StartGenericQuery(std::move(capped_classes), std::move(capped_ids),
                    std::move(callback));
}

void EgCosmeticFiltersHost::StartGenericQuery(
    std::vector<std::string> classes,
    std::vector<std::string> ids,
    GetHiddenClassIdSelectorsCallback callback) {
  EgAdblockService* service = EgAdblockService::Get();
  if (!service || !ShouldFilter() || (classes.empty() && ids.empty())) {
    std::move(callback).Run(std::vector<std::string>());
    return;
  }
  generic_in_flight_ = true;
  service->GetHiddenClassIdSelectors(
      std::move(classes), std::move(ids), exceptions_,
      base::BindOnce(&EgCosmeticFiltersHost::OnGenericSelectors,
                     weak_ptr_factory_.GetWeakPtr(), std::move(callback)));
}

void EgCosmeticFiltersHost::OnGenericSelectors(
    GetHiddenClassIdSelectorsCallback callback,
    std::vector<std::string> selectors) {
  generic_in_flight_ = false;
  std::move(callback).Run(selectors);
}

bool EgCosmeticFiltersHost::ShouldFilter() const {
  content::RenderFrameHost& frame = render_frame_host();
  PrefService* prefs = user_prefs::UserPrefs::Get(frame.GetBrowserContext());
  if (!prefs) {
    return false;
  }
  // Why the outermost main frame: Shields modes are per top-level site, and
  // its committed URL is the browser's own.
  const GURL& top_url = frame.GetOutermostMainFrame()->GetLastCommittedURL();
  return ShouldFilterSite(prefs->GetBoolean(pref_names::kShieldsEnabled),
                          prefs->GetDict(pref_names::kShieldsSites), top_url);
}

}  // namespace eg::shields
