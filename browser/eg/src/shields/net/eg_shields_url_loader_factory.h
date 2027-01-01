// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shields request proxy (P3-06). A URLLoaderFactory in the browser process,
// put in front of the network service by
// ChromeContentBrowserClient::WillCreateURLLoaderFactory (as Brave does, not
// inside the network service). For each http(s) navigation and subresource
// request it asks EgAdblockService (whose engine runs on its own sequence,
// never on the UI thread) and then blocks the request
// (net::ERR_BLOCKED_BY_CLIENT), answers it with the $redirect resource, or
// sends it on, adding the $csp directives to a document response. Each
// server redirect is checked again before the page sees it. The top-level
// site's Shields mode (P3-07, eg_shields_site_mode.h) decides how strict it
// is; off sends every request straight on.
//
// Not covered yet: $removeparam rewrites are not applied.

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_URL_LOADER_FACTORY_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_URL_LOADER_FACTORY_H_

#include "content/public/browser/content_browser_client.h"

namespace content {
class BrowserContext;
class RenderFrameHost;
}  // namespace content

namespace net {
class IsolationInfo;
}  // namespace net

namespace network {
class URLLoaderFactoryBuilder;
}  // namespace network

namespace url {
class Origin;
}  // namespace url

namespace eg::shields {

// Adds the Shields proxy to `factory_builder` for the factory types whose
// requests come from web pages and workers (navigations, document, worker
// and service worker subresources, prefetch and early hints). Downloads and
// DevTools are left alone, and nothing is added when eg.shields.enabled is
// off for the profile or the page is not a web site. `frame` (may be null,
// e.g. for workers) is the tab's frame whose blocked count
// (eg_shields_blocked_counter.h) goes up.
// `request_initiator` and `isolation_info` are the factory's, used to find
// the top-level site when a request does not say. UI thread only.
void MaybeProxyURLLoaderFactory(
    content::BrowserContext* browser_context,
    content::RenderFrameHost* frame,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    network::URLLoaderFactoryBuilder& factory_builder);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_URL_LOADER_FACTORY_H_
