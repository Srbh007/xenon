// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), renderer side: one agent per frame
// (created in ChromeContentRendererClient::RenderFrameCreated). When a
// document element is created it asks the browser for the document's
// cosmetic resources, runs the scriptlets in the main world before any page
// script (YouTube ads) and inserts the hide rules as a user stylesheet.
// After DOMContentLoaded and load it sends the page's classes and ids (one
// batch at a time, each name once) and hides what the generic rules name.
// Ads added later (YouTube, news sites) are caught by a MutationObserver in
// an isolated world that the agent reads at most once a second while the
// page is visible, for up to 30 minutes or 10000 new names per document.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_

#include <deque>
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
#include "third_party/blink/public/platform/web_string.h"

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
  void WasHidden() override;
  void WasShown() override;
  void OnDestruct() override;

 private:
  void ResetForNewDocument();
  // Scans the whole document and queues the classes and ids not seen yet.
  void ScanDocument();
  // Queues names not seen before for this document; returns how many.
  size_t QueueUnseen(const std::vector<std::string>& classes,
                     const std::vector<std::string>& ids);
  // Sends the next queued batch unless one is in flight.
  void SendNextBatch();
  void OnGenericSelectors(const std::vector<std::string>& selectors);

  // DOM-change scan: starts the isolated-world observer and the 1 s timer.
  void StartMutationScan();
  void ResumeMutationTimer();
  // Timer tick: asks the observer for the names it collected.
  void TakeMutations();
  void OnMutationsTaken(std::optional<base::Value> result,
                        base::TimeTicks start_time);
  void StopMutationScan();

  // Why one remote per document: the browser binds the interface per
  // document, so the previous document's pipe is closed.
  mojo::Remote<eg::mojom::EgCosmeticFilters> filters_;
  // Cosmetic filtering runs for the current document.
  bool active_ = false;
  bool generichide_ = false;

  // Names already queued or sent for this document, and the queue.
  std::set<std::string> seen_classes_;
  std::set<std::string> seen_ids_;
  std::deque<std::string> queued_classes_;
  std::deque<std::string> queued_ids_;
  bool batch_in_flight_ = false;

  // Generic hide selectors found so far, as one style sheet replaced in
  // place under one key.
  std::vector<std::string> generic_selectors_;
  std::optional<blink::WebString> generic_sheet_key_;

  // DOM-change scan state.
  bool mutation_scan_on_ = false;
  bool page_hidden_ = false;
  bool take_pending_ = false;
  size_t mutation_items_ = 0;
  base::TimeTicks mutation_scan_started_;
  base::RepeatingTimer mutation_timer_;

  // Why: replies for an older document must not touch the new one.
  base::WeakPtrFactory<EgCosmeticFiltersAgent> weak_ptr_factory_{this};
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_FILTERS_AGENT_H_
