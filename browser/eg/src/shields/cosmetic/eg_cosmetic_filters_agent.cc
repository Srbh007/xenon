// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters_agent.h"

#include <string_view>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/mojom/script/script_evaluation_params.mojom-shared.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/task_type.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_css_origin.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

// DOM-change scan limits (P3-08): one read a second while visible, 30
// minutes a page, 10000 new classes and ids a page.
constexpr base::TimeDelta kMutationScanInterval = base::Seconds(1);
constexpr base::TimeDelta kMutationScanMaxAge = base::Minutes(30);
constexpr size_t kMaxMutationItems = 10000;

// Why an isolated world: the page cannot see or break the observer, and the
// observer sees the same DOM. Why the Chrome-internal world: embedder world
// ids are a fixed list; this one is Chrome's own, and the state lives under
// one unique name in it. The observer only queues added subtrees (at most
// 2000); take() walks them with a budget of 3000 elements a read, keeps an
// unfinished walk for the next read, and hands over at most 1000 classes
// and 1000 ids of at most 256 characters.
constexpr char kObserverScript[] = R"JS((() => {
  if (window.__egCosmetic) return;
  const MAX = 10000, MAX_ROOTS = 2000, WALK = 3000, BATCH = 1000;
  const MAX_NAME = 256;
  const seenC = new Set(), seenI = new Set();
  const st = {c: [], i: [], roots: [], cur: null, n: 0, done: false};
  let obs = null;
  const stop = () => {
    st.done = true; st.roots.length = 0; st.cur = null;
    if (obs) obs.disconnect();
  };
  const add = (el) => {
    if (st.done) return;
    const id = el.id;
    if (typeof id === 'string' && id && id.length <= MAX_NAME &&
        !seenI.has(id)) {
      seenI.add(id); st.i.push(id); st.n++;
    }
    if (el.classList) {
      for (const c of el.classList) {
        if (c.length <= MAX_NAME && !seenC.has(c)) {
          seenC.add(c); st.c.push(c); st.n++;
        }
      }
    }
    if (st.n >= MAX) stop();
  };
  obs = new MutationObserver((records) => {
    for (const r of records) {
      if (st.done) return;
      if (r.type === 'attributes') {
        if (r.target.nodeType === 1) add(r.target);
        continue;
      }
      for (const node of r.addedNodes) {
        if (node.nodeType === 1 && st.roots.length < MAX_ROOTS) {
          st.roots.push(node);
        }
      }
    }
  });
  obs.observe(document.documentElement, {childList: true, subtree: true,
      attributes: true, attributeFilter: ['class', 'id']});
  window.__egCosmetic = {
    take() {
      let budget = WALK;
      while (budget > 0 && !st.done) {
        if (!st.cur) {
          const root = st.roots.shift();
          if (!root) break;
          if (!root.isConnected) continue;
          st.cur = document.createTreeWalker(root, NodeFilter.SHOW_ELEMENT);
          add(st.cur.currentNode);
          budget--;
        }
        let el = null;
        while (budget > 0 && !st.done && (el = st.cur.nextNode())) {
          add(el);
          budget--;
        }
        if (budget > 0) st.cur = null;
      }
      return {c: st.c.splice(0, BATCH), i: st.i.splice(0, BATCH),
              done: st.done && !st.c.length && !st.i.length};
    },
    stop,
  };
})();)JS";

constexpr char kTakeScript[] =
    "window.__egCosmetic ? window.__egCosmetic.take() : null";
constexpr char kStopScript[] =
    "window.__egCosmetic && window.__egCosmetic.stop()";

void AppendStringList(const base::DictValue& dict,
                      std::string_view key,
                      std::vector<std::string>& out) {
  const base::ListValue* list = dict.FindList(key);
  if (!list) {
    return;
  }
  for (const base::Value& value : *list) {
    if (value.is_string()) {
      out.push_back(value.GetString());
    }
  }
}

}  // namespace

EgCosmeticFiltersAgent::EgCosmeticFiltersAgent(
    content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame) {}

EgCosmeticFiltersAgent::~EgCosmeticFiltersAgent() = default;

void EgCosmeticFiltersAgent::ResetForNewDocument() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  filters_.reset();
  active_ = false;
  generichide_ = false;
  seen_classes_.clear();
  seen_ids_.clear();
  queued_classes_.clear();
  queued_ids_.clear();
  batch_in_flight_ = false;
  generic_selectors_.clear();
  generic_sheet_key_.reset();
  mutation_timer_.Stop();
  mutation_scan_on_ = false;
  take_pending_ = false;
  mutation_items_ = 0;
}

void EgCosmeticFiltersAgent::DidCreateDocumentElement() {
  // A new document: forget the previous one and its pending replies.
  ResetForNewDocument();

  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  // Why http(s) only: about:blank, data: and chrome:// pages carry no ads
  // the lists target, and Shields modes are keyed by web origins. The
  // browser decides from its own URL; this check only saves the call.
  const GURL url = frame->GetDocument().Url();
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  render_frame()->GetBrowserInterfaceBroker().GetInterface(
      filters_.BindNewPipeAndPassReceiver());

  // Why a sync call: scriptlets must be in place before the parser runs the
  // page's first script. The browser answers "" at once while its engine is
  // loading, so this never waits behind a list compile.
  std::string json;
  if (!filters_->GetCosmeticResources(&json) || json.empty()) {
    filters_.reset();
    return;
  }
  std::optional<EgCosmeticResources> resources = ParseCosmeticResources(json);
  if (!resources) {
    filters_.reset();
    return;
  }
  active_ = true;
  generichide_ = resources->generichide;

  if (!resources->injected_script.empty()) {
    // Main world: the scriptlets change what page scripts see (for example
    // ytInitialPlayerResponse). Script run through this call is not subject
    // to the page's CSP.
    frame->ExecuteScript(blink::WebScriptSource(
        blink::WebString::FromUtf8(resources->injected_script)));
  }
  const std::string css = BuildHideStylesheet(resources->hide_selectors,
                                              resources->style_rules);
  if (!css.empty()) {
    // Why user origin: user !important rules beat the page's own
    // !important rules, so a page cannot undo a hide rule.
    frame->GetDocument().InsertStyleSheet(blink::WebString::FromUtf8(css),
                                          /*key=*/nullptr,
                                          blink::WebCssOrigin::kUser);
  }
}

void EgCosmeticFiltersAgent::DidDispatchDOMContentLoadedEvent() {
  ScanDocument();
  StartMutationScan();
}

void EgCosmeticFiltersAgent::DidFinishLoad() {
  // Why again at load: scripts add many ad containers after
  // DOMContentLoaded; only names not seen before are queued.
  ScanDocument();
}

void EgCosmeticFiltersAgent::WasHidden() {
  page_hidden_ = true;
  mutation_timer_.Stop();
}

void EgCosmeticFiltersAgent::WasShown() {
  page_hidden_ = false;
  ResumeMutationTimer();
}

void EgCosmeticFiltersAgent::OnDestruct() {
  delete this;
}

void EgCosmeticFiltersAgent::ScanDocument() {
  if (!active_ || generichide_ || !filters_.is_bound()) {
    return;
  }
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  std::vector<std::string> classes;
  std::vector<std::string> ids;
  const std::vector<blink::WebElement> elements =
      frame->GetDocument().QuerySelectorAll(
          blink::WebString::FromUtf8("[class],[id]"));
  size_t seen = 0;
  for (const blink::WebElement& element : elements) {
    if (++seen > kMaxClassIdQueryElements) {
      break;
    }
    std::string id = element.GetIdAttribute().Utf8();
    if (!id.empty()) {
      ids.push_back(std::move(id));
    }
    const std::string class_attr =
        element.GetAttribute(blink::WebString::FromUtf8("class")).Utf8();
    for (std::string_view name :
         base::SplitStringPiece(class_attr, " \t\n\r\f", base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)) {
      classes.emplace_back(name);
    }
  }
  QueueUnseen(classes, ids);
  SendNextBatch();
}

size_t EgCosmeticFiltersAgent::QueueUnseen(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids) {
  size_t added = 0;
  // Why drop long names here too: they can never match a rule and would
  // only fill the batch the browser caps anyway.
  for (const std::string& name : classes) {
    if (!name.empty() && name.size() <= kMaxClassIdNameBytes &&
        seen_classes_.insert(name).second) {
      queued_classes_.push_back(name);
      ++added;
    }
  }
  for (const std::string& id : ids) {
    if (!id.empty() && id.size() <= kMaxClassIdNameBytes &&
        seen_ids_.insert(id).second) {
      queued_ids_.push_back(id);
      ++added;
    }
  }
  return added;
}

void EgCosmeticFiltersAgent::SendNextBatch() {
  if (!active_ || batch_in_flight_ || !filters_.is_bound()) {
    return;
  }
  std::vector<std::string> classes;
  std::vector<std::string> ids;
  // Names past the batch limits stay queued for the next batch.
  TakeClassIdBatch(queued_classes_, queued_ids_, classes, ids);
  if (classes.empty() && ids.empty()) {
    return;
  }
  batch_in_flight_ = true;
  filters_->GetHiddenClassIdSelectors(
      classes, ids,
      base::BindOnce(&EgCosmeticFiltersAgent::OnGenericSelectors,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EgCosmeticFiltersAgent::OnGenericSelectors(
    const std::vector<std::string>& selectors) {
  batch_in_flight_ = false;
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (frame && !selectors.empty() &&
      generic_selectors_.size() < kMaxHideSelectors) {
    for (const std::string& selector : selectors) {
      if (generic_selectors_.size() >= kMaxHideSelectors) {
        break;
      }
      generic_selectors_.push_back(selector);
    }
    blink::WebDocument document = frame->GetDocument();
    const blink::WebString css = blink::WebString::FromUtf8(
        BuildHideStylesheet(generic_selectors_, /*style_rules=*/{}));
    // Why one key: the generic sheet is replaced in place, so a long-lived
    // page keeps one style sheet instead of one per batch.
    if (generic_sheet_key_) {
      document.RemoveInsertedStyleSheet(*generic_sheet_key_,
                                        blink::WebCssOrigin::kUser);
      document.InsertStyleSheet(css, &*generic_sheet_key_,
                                blink::WebCssOrigin::kUser);
    } else {
      generic_sheet_key_ = document.InsertStyleSheet(
          css, /*key=*/nullptr, blink::WebCssOrigin::kUser);
    }
  }
  SendNextBatch();
}

void EgCosmeticFiltersAgent::StartMutationScan() {
  // Why the same gate as the first scan: no generic rules, no observer;
  // non-http(s) frames never become active.
  if (!active_ || generichide_ || !filters_.is_bound() || mutation_scan_on_) {
    return;
  }
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  frame->ExecuteScriptInIsolatedWorld(
      ISOLATED_WORLD_ID_CHROME_INTERNAL,
      blink::WebScriptSource(blink::WebString::FromUtf8(kObserverScript)),
      blink::BackForwardCacheAware::kAllow);
  mutation_scan_on_ = true;
  mutation_scan_started_ = base::TimeTicks::Now();
  // Why the frame's task runner: it pauses while the page is frozen or in
  // the back-forward cache.
  mutation_timer_.SetTaskRunner(
      render_frame()->GetTaskRunner(blink::TaskType::kInternalDefault));
  ResumeMutationTimer();
}

void EgCosmeticFiltersAgent::ResumeMutationTimer() {
  // Why not while hidden: a background tab needs no new hide rules until
  // it is shown; the observer keeps collecting meanwhile.
  if (!mutation_scan_on_ || page_hidden_ || mutation_timer_.IsRunning()) {
    return;
  }
  mutation_timer_.Start(FROM_HERE, kMutationScanInterval, this,
                        &EgCosmeticFiltersAgent::TakeMutations);
}

void EgCosmeticFiltersAgent::TakeMutations() {
  if (base::TimeTicks::Now() - mutation_scan_started_ > kMutationScanMaxAge ||
      mutation_items_ >= kMaxMutationItems) {
    StopMutationScan();
    return;
  }
  // Why: one read at a time, and none while a batch is still queued; a
  // slow page must not pile up work.
  if (take_pending_ || !queued_classes_.empty() || !queued_ids_.empty()) {
    return;
  }
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  take_pending_ = true;
  const blink::WebScriptSource source(blink::WebString::FromUtf8(kTakeScript));
  frame->RequestExecuteScript(
      ISOLATED_WORLD_ID_CHROME_INTERNAL, base::span_from_ref(source),
      blink::mojom::UserActivationOption::kDoNotActivate,
      blink::mojom::EvaluationTiming::kAsynchronous,
      blink::mojom::LoadEventBlockingOption::kDoNotBlock,
      base::BindOnce(&EgCosmeticFiltersAgent::OnMutationsTaken,
                     weak_ptr_factory_.GetWeakPtr()),
      blink::BackForwardCacheAware::kAllow,
      blink::mojom::WantResultOption::kWantResult,
      blink::mojom::PromiseResultOption::kDoNotWait, blink::WebString());
}

void EgCosmeticFiltersAgent::OnMutationsTaken(
    std::optional<base::Value> result,
    base::TimeTicks /*start_time*/) {
  take_pending_ = false;
  if (!result || !result->is_dict()) {
    return;
  }
  const base::DictValue& dict = result->GetDict();
  std::vector<std::string> classes;
  std::vector<std::string> ids;
  AppendStringList(dict, "c", classes);
  AppendStringList(dict, "i", ids);
  mutation_items_ += QueueUnseen(classes, ids);
  SendNextBatch();
  if (dict.FindBool("done").value_or(false)) {
    StopMutationScan();
  }
}

void EgCosmeticFiltersAgent::StopMutationScan() {
  mutation_timer_.Stop();
  if (!mutation_scan_on_) {
    return;
  }
  mutation_scan_on_ = false;
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  frame->ExecuteScriptInIsolatedWorld(
      ISOLATED_WORLD_ID_CHROME_INTERNAL,
      blink::WebScriptSource(blink::WebString::FromUtf8(kStopScript)),
      blink::BackForwardCacheAware::kAllow);
}

}  // namespace eg::shields
