// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), browser side: one host per frame that
// answers the renderer agent from the browser-wide EgAdblockService. It
// checks the profile's Shields switch and the top site's mode
// (eg.shields.enabled, eg.shields.sites) on every call, so a change in the
// Shields page applies from the next page load.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_

#include <string>
#include <vector>

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters.mojom.h"
#include "content/public/browser/global_routing_id.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

class GURL;

namespace content {
class RenderFrameHost;
}  // namespace content

namespace eg::shields {

class EgCosmeticFiltersHost : public eg::mojom::EgCosmeticFilters {
 public:
  // Frame binder for PopulateChromeFrameBinders(). The host lives as long
  // as the renderer keeps its end of the pipe (self-owned receiver).
  static void Bind(
      content::RenderFrameHost* render_frame_host,
      mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver);

  explicit EgCosmeticFiltersHost(content::GlobalRenderFrameHostId frame_id);
  EgCosmeticFiltersHost(const EgCosmeticFiltersHost&) = delete;
  EgCosmeticFiltersHost& operator=(const EgCosmeticFiltersHost&) = delete;
  ~EgCosmeticFiltersHost() override;

  // eg::mojom::EgCosmeticFilters:
  void GetUrlCosmeticResources(
      const GURL& url,
      GetUrlCosmeticResourcesCallback callback) override;
  void GetHiddenClassIdSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      const std::vector<std::string>& exceptions,
      GetHiddenClassIdSelectorsCallback callback) override;

 private:
  // Why the document URL for a main frame: while its document is being
  // created the browser may not have seen the commit yet, so the frame's
  // last committed URL can still be the previous page.
  bool ShouldFilter(const GURL& document_url) const;

  const content::GlobalRenderFrameHostId frame_id_;
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_
