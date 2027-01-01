// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters_agent.h"

#include <optional>
#include <string_view>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/mojom/script/script_evaluation_params.mojom-shared.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
#include "third_party/blink/public/platform/task_type.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_css_origin.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

// DOM-change scan limits (P3-08): one read a second, 30 minutes a page,
// 10000 new classes and ids a page.
constexpr base::TimeDelta kMutationScanInterval = base::Seconds(1);
constexpr base::TimeDelta kMutationScanMaxAge = base::Minutes(30);
constexpr size_t kMaxMutationItems = 10000;

// Why an isolated world: the page cannot see or break the observer, and the
// observer sees the same DOM. Why the Chrome-internal world: embedder world
// ids are a fixed list; this one is Chrome's own, and the state lives under
// one unique name in it. take() hands over at most 1000 of each per read.
constexpr char kObserverScript[] = R"JS((() => {
  if (window.__egCosmetic) return;
  const MAX = 10000;
  const seenC = new Set(), seenI = new Set();
  const st = {c: [], i: [], n: 0, done: false};
  let obs = null;
  const stop = () => { st.done = true; if (obs) obs.disconnect(); };
  const add = (el) => {
    if (st.done || !el || el.nodeType !== 1) return;
    const id = el.id;
    if (typeof id === 'string' && id && !seenI.has(id)) {
      seenI.add(id); st.i.push(id); st.n++;
    }
    if (el.classList) {
      for (const c of el.classList) {
        if (!seenC.has(c)) { seenC.add(c); st.c.push(c); st.n++; }
      }
    }
    if (st.n >= MAX) stop();
  };
  obs = new MutationObserver((records) => {
    for (const r of records) {
      if (st.done) return;
      if (r.type === 'attributes') { add(r.target); continue; }
      for (const node of r.addedNodes) {
        if (node.nodeType !== 1) continue;
        add(node);
        for (const el of node.querySelectorAll('[class],[id]')) add(el);
      }
    }
  });
  obs.observe(document.documentElement, {childList: true, subtree: true,
      attributes: true, attributeFilter: ['class', 'id']});
  window.__egCosmetic = {
    take() {
      return {c: st.c.splice(0, 1000), i: st.i.splice(0, 1000),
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
    if (value.is_string() && !value.GetString().empty()) {
      out.push_back(value.GetString());
    }
  }
}

// Why user origin: user !important rules beat the page's own !important
// rules, so a page cannot undo a hide rule from its stylesheet.
void InsertUserStylesheet(blink::WebDocument document,
                          const std::string& css) {
  if (css.empty()) {
    return;
  }
  document.InsertStyleSheet(blink::WebString::FromUtf8(css),
                            /*key=*/nullptr, blink::WebCssOrigin::kUser);
}

}  // namespace

EgCosmeticFiltersAgent::EgCosmeticFiltersAgent(
    content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame) {}

EgCosmeticFiltersAgent::~EgCosmeticFiltersAgent() = default;

void EgCosmeticFiltersAgent::DidCreateDocumentElement() {
  // A new document: forget the previous one and its pending replies.
  weak_ptr_factory_.InvalidateWeakPtrs();
  mutation_timer_.Stop();
  take_pending_ = false;
  mutation_items_sent_ = 0;
  filters_.reset();
  active_ = false;
  generichide_ = false;
  exceptions_.clear();
  sent_classes_.clear();
  sent_ids_.clear();

  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  const GURL url = frame->GetDocument().Url();
  // Why http(s) only: about:blank, data: and chrome:// pages carry no ads
  // the lists target, and Shields modes are keyed by web origins.
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  render_frame()->GetBrowserInterfaceBroker().GetInterface(
      filters_.BindNewPipeAndPassReceiver());

  // Why a sync call: scriptlets must be in place before the parser runs the
  // page's first script; the engine answers in about a millisecond.
  std::string json;
  if (!filters_->GetUrlCosmeticResources(url, &json) || json.empty()) {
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
  exceptions_ = std::move(resources->exceptions);

  if (!resources->injected_script.empty()) {
    // Main world: the scriptlets change what page scripts see (for example
    // ytInitialPlayerResponse). Script run through this call is not subject
    // to the page's CSP.
    frame->ExecuteScript(blink::WebScriptSource(
        blink::WebString::FromUtf8(resources->injected_script)));
  }
  InsertUserStylesheet(frame->GetDocument(),
                       BuildHideStylesheet(resources->hide_selectors,
                                           resources->style_rules));
}

void EgCosmeticFiltersAgent::DidDispatchDOMContentLoadedEvent() {
  QueryGenericSelectors();
  StartMutationScan();
}

void EgCosmeticFiltersAgent::DidFinishLoad() {
  // Why again at load: scripts add most ad containers after DOMContentLoaded;
  // only classes and ids not sent before go out.
  QueryGenericSelectors();
}

void EgCosmeticFiltersAgent::OnDestruct() {
  delete this;
}

void EgCosmeticFiltersAgent::QueryGenericSelectors() {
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
    const std::string id = element.GetIdAttribute().Utf8();
    if (!id.empty()) {
      ids.push_back(id);
    }
    const std::string class_attr =
        element.GetAttribute(blink::WebString::FromUtf8("class")).Utf8();
    for (std::string_view name :
         base::SplitStringPiece(class_attr, " \t\n\r\f", base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)) {
      classes.emplace_back(name);
    }
  }
  SendUnseen(classes, ids);
}

void EgCosmeticFiltersAgent::SendUnseen(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids) {
  std::vector<std::string> new_classes;
  std::vector<std::string> new_ids;
  for (const std::string& name : classes) {
    if (new_classes.size() >= kMaxClassIdBatch) {
      break;
    }
    if (sent_classes_.insert(name).second) {
      new_classes.push_back(name);
    }
  }
  for (const std::string& id : ids) {
    if (new_ids.size() >= kMaxClassIdBatch) {
      break;
    }
    if (sent_ids_.insert(id).second) {
      new_ids.push_back(id);
    }
  }
  if (new_classes.empty() && new_ids.empty()) {
    return;
  }
  if (mutation_timer_.IsRunning()) {
    mutation_items_sent_ += new_classes.size() + new_ids.size();
  }
  filters_->GetHiddenClassIdSelectors(
      new_classes, new_ids, exceptions_,
      base::BindOnce(&EgCosmeticFiltersAgent::OnGenericSelectors,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EgCosmeticFiltersAgent::StartMutationScan() {
  // Why the same gate as the first scan: no generic rules, no observer;
  // non-http(s) frames never become active.
  if (!active_ || generichide_ || !filters_.is_bound() ||
      mutation_timer_.IsRunning()) {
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
  mutation_scan_started_ = base::TimeTicks::Now();
  // Why the frame's task runner: it pauses while the page is frozen or in
  // the back-forward cache, so a hidden page costs nothing.
  mutation_timer_.SetTaskRunner(
      render_frame()->GetTaskRunner(blink::TaskType::kInternalDefault));
  mutation_timer_.Start(FROM_HERE, kMutationScanInterval, this,
                        &EgCosmeticFiltersAgent::TakeMutations);
}

void EgCosmeticFiltersAgent::TakeMutations() {
  if (base::TimeTicks::Now() - mutation_scan_started_ > kMutationScanMaxAge ||
      mutation_items_sent_ >= kMaxMutationItems) {
    StopMutationScan();
    return;
  }
  // Why: one read at a time; a slow page must not queue reads.
  if (take_pending_) {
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
  SendUnseen(classes, ids);
  if (dict.FindBool("done").value_or(false)) {
    StopMutationScan();
  }
}

void EgCosmeticFiltersAgent::StopMutationScan() {
  mutation_timer_.Stop();
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame) {
    return;
  }
  frame->ExecuteScriptInIsolatedWorld(
      ISOLATED_WORLD_ID_CHROME_INTERNAL,
      blink::WebScriptSource(blink::WebString::FromUtf8(kStopScript)),
      blink::BackForwardCacheAware::kAllow);
}

void EgCosmeticFiltersAgent::OnGenericSelectors(
    const std::vector<std::string>& selectors) {
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  if (!frame || selectors.empty()) {
    return;
  }
  InsertUserStylesheet(frame->GetDocument(),
                       BuildHideStylesheet(selectors, /*style_rules=*/{}));
}

}  // namespace eg::shields
