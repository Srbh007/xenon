// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters_host.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"
#include "chrome/browser/eg/shields/eg_adblock_service.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/render_frame_host.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

// Why a cap: the renderer is not trusted to keep its batches small.
std::vector<std::string> Capped(const std::vector<std::string>& in) {
  if (in.size() <= kMaxClassIdBatch) {
    return in;
  }
  return std::vector<std::string>(in.begin(), in.begin() + kMaxClassIdBatch);
}

}  // namespace

// static
void EgCosmeticFiltersHost::Bind(
    content::RenderFrameHost* render_frame_host,
    mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver) {
  mojo::MakeSelfOwnedReceiver(
      std::make_unique<EgCosmeticFiltersHost>(render_frame_host->GetGlobalId()),
      std::move(receiver));
}

EgCosmeticFiltersHost::EgCosmeticFiltersHost(
    content::GlobalRenderFrameHostId frame_id)
    : frame_id_(frame_id) {}

EgCosmeticFiltersHost::~EgCosmeticFiltersHost() = default;

void EgCosmeticFiltersHost::GetUrlCosmeticResources(
    const GURL& url,
    GetUrlCosmeticResourcesCallback callback) {
  EgAdblockService* service = EgAdblockService::Get();
  if (!service || !ShouldFilter(url)) {
    std::move(callback).Run(std::string());
    return;
  }
  // Why a wrapper: the mojo callback takes const std::string&, the service
  // hands over its string by value.
  service->GetUrlCosmeticResources(
      url, base::BindOnce(
               [](GetUrlCosmeticResourcesCallback reply, std::string json) {
                 std::move(reply).Run(json);
               },
               std::move(callback)));
}

void EgCosmeticFiltersHost::GetHiddenClassIdSelectors(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids,
    const std::vector<std::string>& exceptions,
    GetHiddenClassIdSelectorsCallback callback) {
  EgAdblockService* service = EgAdblockService::Get();
  content::RenderFrameHost* frame =
      content::RenderFrameHost::FromID(frame_id_);
  if (!service || !frame || !ShouldFilter(frame->GetLastCommittedURL())) {
    std::move(callback).Run(std::vector<std::string>());
    return;
  }
  service->GetHiddenClassIdSelectors(
      Capped(classes), Capped(ids), Capped(exceptions),
      base::BindOnce(
          [](GetHiddenClassIdSelectorsCallback reply,
             std::vector<std::string> selectors) {
            std::move(reply).Run(selectors);
          },
          std::move(callback)));
}

bool EgCosmeticFiltersHost::ShouldFilter(const GURL& document_url) const {
  content::RenderFrameHost* frame =
      content::RenderFrameHost::FromID(frame_id_);
  if (!frame) {
    return false;
  }
  PrefService* prefs = user_prefs::UserPrefs::Get(frame->GetBrowserContext());
  if (!prefs) {
    return false;
  }
  content::RenderFrameHost* top = frame->GetOutermostMainFrame();
  const GURL& top_url =
      top == frame ? document_url : top->GetLastCommittedURL();
  return ShouldFilterSite(prefs->GetBoolean(pref_names::kShieldsEnabled),
                          prefs->GetDict(pref_names::kShieldsSites), top_url);
}

}  // namespace eg::shields
