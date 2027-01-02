// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_request_policy.h"

namespace eg::shields {

namespace {

constexpr char kMainFrame[] = "main_frame";
constexpr char kSubFrame[] = "sub_frame";

}  // namespace

std::string_view RequestTypeFor(network::mojom::RequestDestination destination,
                                bool is_main_frame) {
  using Destination = network::mojom::RequestDestination;
  switch (destination) {
    case Destination::kDocument:
      return is_main_frame ? kMainFrame : kSubFrame;
    case Destination::kFrame:
    case Destination::kIframe:
    case Destination::kFencedframe:
      return kSubFrame;
    case Destination::kScript:
    case Destination::kWorker:
    case Destination::kSharedWorker:
    case Destination::kServiceWorker:
    case Destination::kAudioWorklet:
    case Destination::kPaintWorklet:
    case Destination::kSpeculationRules:
      return "script";
    case Destination::kStyle:
    case Destination::kXslt:
      return "stylesheet";
    case Destination::kImage:
      return "image";
    case Destination::kFont:
      return "font";
    case Destination::kAudio:
    case Destination::kVideo:
    case Destination::kTrack:
      return "media";
    case Destination::kObject:
    case Destination::kEmbed:
      return "object";
    case Destination::kReport:
      return "ping";
    // Why: fetch() and XMLHttpRequest have no destination.
    case Destination::kEmpty:
    case Destination::kJson:
    case Destination::kText:
      return "xmlhttprequest";
    default:
      return "other";
  }
}

bool IsDocumentRequestType(std::string_view request_type) {
  return request_type == kMainFrame || request_type == kSubFrame;
}

ShieldsAction DecideRequest(ShieldsMode mode,
                            std::string_view request_type,
                            bool first_party,
                            const ShieldsEngineAnswer& answer,
                            bool allow_stub) {
  if (mode == ShieldsMode::kOff || !answer.matched) {
    return ShieldsAction::kAllow;
  }
  // Why: lists are written for third-party ads; in standard mode a site's
  // own files (and its own pages) stay unless a rule is marked $important.
  if (mode == ShieldsMode::kStandard && first_party && !answer.important) {
    return ShieldsAction::kAllow;
  }
  if (answer.has_redirect && allow_stub &&
      !IsDocumentRequestType(request_type)) {
    return ShieldsAction::kRedirect;
  }
  return ShieldsAction::kBlock;
}

ShieldsAction DecideRedirect(ShieldsMode mode,
                             std::string_view request_type,
                             bool first_party,
                             const ShieldsEngineAnswer& answer) {
  return DecideRequest(mode, request_type, first_party, answer,
                       /*allow_stub=*/false);
}

}  // namespace eg::shields
