// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Xenon new tab page URL, chrome://eg-newtab/ (B6-D6). One place for the
// URL so search.cc, the omnibox and the tab strip agree on it.

#ifndef CHROME_BROWSER_EG_WEBUI_NEWTAB_URL_EG_NEWTAB_URL_H_
#define CHROME_BROWSER_EG_WEBUI_NEWTAB_URL_EG_NEWTAB_URL_H_

#include "url/gurl.h"
#include "url/origin.h"

namespace eg::newtab_url {

// chrome://eg-newtab/ (host eg::webui::kNewTabHost).
GURL GetEgNewTabUrl();

// True for any valid chrome://eg-newtab URL, whatever its path or query.
bool IsEgNewTabUrl(const GURL& url);

// True for the chrome://eg-newtab origin. Opaque origins never match.
bool IsEgNewTabOrigin(const url::Origin& origin);

}  // namespace eg::newtab_url

#endif  // CHROME_BROWSER_EG_WEBUI_NEWTAB_URL_EG_NEWTAB_URL_H_
