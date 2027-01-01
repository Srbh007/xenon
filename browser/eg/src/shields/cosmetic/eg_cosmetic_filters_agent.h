// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), renderer side: one agent per frame
// (created in ChromeContentRendererClient::RenderFrameCreated). When a
// document element is created it asks the browser for the page's cosmetic
// resources, runs the scriptlets in the main world before any page script
// (YouTube ads) and inserts the hide rules as a user stylesheet. After
// DOMContentLoaded and load it sends the page's classes and ids once each
// and hides what the generic rules name. Ads added later (YouTube, news
// sites) are caught by a MutationObserver in an isolated world that the
// agent reads at most once a second, for up to 30 minutes or 10000 new
// classes and ids per document.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters.mojom.h"
#include "content/public/renderer/render_frame_observer.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace eg::shields {

class EgCosmeticFiltersAgent : public content::RenderFrameObserver {
 public:
  // Owned by `render_frame`; deletes itself in OnDestruct().
  explicit EgCosmeticFiltersAgent(content::RenderFrame* render_frame);
  EgCosmeticFiltersAgent(const EgCosmeticFiltersAgent&) = delete;
  EgCosmeticFiltersAgent& operator=(const EgCosmeticFiltersAgent&) = delete;
  ~EgCosmeticFiltersAgent() override;

  // content::RenderFrameObserver:
  void DidCreateDocumentElement() override;
  void DidDispatchDOMContentLoadedEvent() override;
  void DidFinishLoad() override;
  void OnDestruct() override;

 private:
  // Scans the whole document and sends the classes and ids not sent before.
  void QueryGenericSelectors();
  // Sends the entries of `classes` and `ids` not sent before for this
  // document; counts them toward the 10000 cap.
  void SendUnseen(const std::vector<std::string>& classes,
                  const std::vector<std::string>& ids);
  void OnGenericSelectors(const std::vector<std::string>& selectors);

  // DOM-change scan: starts the isolated-world observer and the 1 s timer.
  void StartMutationScan();
  // Timer tick: asks the observer for the names it collected.
  void TakeMutations();
  void OnMutationsTaken(std::optional<base::Value> result,
                        base::TimeTicks start_time);
  void StopMutationScan();

  // Why one remote per document: the browser binds the interface per
  // document, so the previous document's pipe may already be closed.
  mojo::Remote<eg::mojom::EgCosmeticFilters> filters_;
  // Cosmetic filtering runs for the current document.
  bool active_ = false;
  bool generichide_ = false;
  std::vector<std::string> exceptions_;
  std::set<std::string> sent_classes_;
  std::set<std::string> sent_ids_;
  // New classes and ids sent after the first scan, for the 10000 cap.
  size_t mutation_items_sent_ = 0;
  base::TimeTicks mutation_scan_started_;
  base::RepeatingTimer mutation_timer_;
  bool take_pending_ = false;

  // Why: replies for an older document must not touch the new one.
  base::WeakPtrFactory<EgCosmeticFiltersAgent> weak_ptr_factory_{this};
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_
