// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shields request policy (P3-06): the pure decisions of the request proxy,
// kept apart from the Mojo plumbing so unit tests can cover them. Which
// adblock-rust request type a fetch destination is, and what to do with a
// request once the engine has answered, given the site's Shields mode.

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_REQUEST_POLICY_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_REQUEST_POLICY_H_

#include <string_view>

#include "chrome/browser/eg/shields/net/eg_shields_site_mode.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

namespace eg::shields {

enum class ShieldsAction {
  // Send the request on unchanged.
  kAllow,
  // Fail it with net::ERR_BLOCKED_BY_CLIENT; nothing reaches the network.
  kBlock,
  // Answer it with the $redirect resource (a data: URL) instead.
  kRedirect,
};

// adblock-rust's name for a request to `destination`: "main_frame",
// "sub_frame", "script", "stylesheet", "image", "font", "media", "object",
// "ping", "xmlhttprequest" or "other". `is_main_frame` tells a top-level
// document from other kDocument requests.
std::string_view RequestTypeFor(network::mojom::RequestDestination destination,
                                bool is_main_frame);

// True for "main_frame" and "sub_frame": the only types $csp rules add to.
bool IsDocumentRequestType(std::string_view request_type);

// What the engine said about one request, in plain values.
struct ShieldsEngineAnswer {
  bool matched = false;
  bool important = false;
  bool has_redirect = false;
};

// The action for a request of `request_type` whose top-level site runs in
// `mode`. `first_party`: the request's host shares the site's registrable
// domain. Standard mode lets first-party requests through unless an
// $important rule matched. A $redirect stub is served only when
// `allow_stub` (subresources of documents; never a worker's main script)
// and never for a document; otherwise the request is blocked.
ShieldsAction DecideRequest(ShieldsMode mode,
                            std::string_view request_type,
                            bool first_party,
                            const ShieldsEngineAnswer& answer,
                            bool allow_stub);

// The action for a server redirect to a new URL, judged like a new request.
// Never kRedirect: the stub cannot replace a redirect already under way, so
// a matching $redirect rule blocks it.
ShieldsAction DecideRedirect(ShieldsMode mode,
                             std::string_view request_type,
                             bool first_party,
                             const ShieldsEngineAnswer& answer);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_REQUEST_POLICY_H_
