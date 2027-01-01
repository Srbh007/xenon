// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), browser side: one host per document (a
// content::DocumentService, so it dies with the document and never answers
// for the next one). It answers the renderer agent from the browser-wide
// EgAdblockService using the browser's own committed URL of the document
// and of the top frame, and checks the profile's Shields switch and the top
// site's mode (eg.shields.enabled, eg.shields.sites) on every call. The
// page's generic exceptions stay here; the renderer only sends names.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_

#include <string>
#include <vector>

#include "base/memory/self_deleting.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters.mojom.h"
#include "content/public/browser/document_service.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"

namespace content {
class RenderFrameHost;
}  // namespace content

namespace eg::shields {

class EgCosmeticFiltersHost
    : public content::DocumentService<eg::mojom::EgCosmeticFilters> {
 public:
  // Frame binder for PopulateChromeFrameBinders().
  static void Bind(
      content::RenderFrameHost* render_frame_host,
      mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver);

  // Use Bind(); the pass key keeps construction to base::MakeSelfDeleting().
  EgCosmeticFiltersHost(
      content::RenderFrameHost& render_frame_host,
      mojo::PendingReceiver<eg::mojom::EgCosmeticFilters> receiver,
      base::SelfDeletingPassKey key);
  EgCosmeticFiltersHost(const EgCosmeticFiltersHost&) = delete;
  EgCosmeticFiltersHost& operator=(const EgCosmeticFiltersHost&) = delete;

  // eg::mojom::EgCosmeticFilters:
  void GetCosmeticResources(GetCosmeticResourcesCallback callback) override;
  void GetHiddenClassIdSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      GetHiddenClassIdSelectorsCallback callback) override;

 private:
  // Why private: DocumentService deletes itself.
  ~EgCosmeticFiltersHost() override;

  bool ShouldFilter() const;
  void OnResources(GetCosmeticResourcesCallback callback, std::string json);
  void OnExceptionsParsed(std::vector<std::string> exceptions);
  void StartGenericQuery(std::vector<std::string> classes,
                         std::vector<std::string> ids,
                         GetHiddenClassIdSelectorsCallback callback);
  void OnGenericSelectors(GetHiddenClassIdSelectorsCallback callback,
                          std::vector<std::string> selectors);

  // Cosmetic resources were sent for this document (generic queries are
  // answered only then).
  bool resources_sent_ = false;
  // The page's #@# exceptions, parsed off the UI thread.
  bool exceptions_ready_ = false;
  std::vector<std::string> exceptions_;
  // Why one at a time: a busy page must not flood the engine sequence.
  bool generic_in_flight_ = false;
  // A batch that arrived before the exceptions were parsed.
  std::vector<std::string> waiting_classes_;
  std::vector<std::string> waiting_ids_;
  GetHiddenClassIdSelectorsCallback waiting_callback_;

  base::WeakPtrFactory<EgCosmeticFiltersHost> weak_ptr_factory_{this};
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_HOST_H_
