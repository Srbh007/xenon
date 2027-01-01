// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_filters_agent.h"

#include <optional>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/platform/browser_interface_broker_proxy.h"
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
    if (!id.empty() && ids.size() < kMaxClassIdBatch &&
        sent_ids_.insert(id).second) {
      ids.push_back(id);
    }
    const std::string class_attr =
        element.GetAttribute(blink::WebString::FromUtf8("class")).Utf8();
    for (std::string_view name :
         base::SplitStringPiece(class_attr, " \t\n\r\f", base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)) {
      if (classes.size() >= kMaxClassIdBatch) {
        break;
      }
      std::string class_name(name);
      if (sent_classes_.insert(class_name).second) {
        classes.push_back(std::move(class_name));
      }
    }
  }
  if (classes.empty() && ids.empty()) {
    return;
  }
  filters_->GetHiddenClassIdSelectors(
      classes, ids, exceptions_,
      base::BindOnce(&EgCosmeticFiltersAgent::OnGenericSelectors,
                     weak_ptr_factory_.GetWeakPtr()));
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
