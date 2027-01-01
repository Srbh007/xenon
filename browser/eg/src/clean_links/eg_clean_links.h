// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) clean links (P5-02, DM8, F41): when a link is copied from the
// address bar or with "Copy link address", tracking parameters (utm_*,
// fbclid, gclid and similar) are removed, so a shared link carries no
// tracking junk and still opens the same page. Profile pref
// eg.shields.clean_links (default true) turns it off.

#ifndef CHROME_BROWSER_EG_CLEAN_LINKS_EG_CLEAN_LINKS_H_
#define CHROME_BROWSER_EG_CLEAN_LINKS_EG_CLEAN_LINKS_H_

#include <string>
#include <string_view>

class GURL;
class PrefService;

namespace eg::clean_links {

// True when `key` (a query parameter name, any case) is a known tracking
// parameter: every utm_* name, plus click ids such as fbclid and gclid.
bool IsTrackingParam(std::string_view key);

// Returns `url` without its tracking query parameters. Other parameters keep
// their order and their exact bytes; an emptied query is removed. Only
// http(s) URLs change; any other URL is returned as it is.
GURL StripTrackingParams(const GURL& url);

// StripTrackingParams() when eg.shields.clean_links is on in `prefs`;
// otherwise (or when `prefs` is null) `url` unchanged.
GURL CleanUrlForCopy(const PrefService* prefs, const GURL& url);

// Address bar copy: when `text` is a whole http(s) URL with tracking
// parameters and the pref is on, rewrites `text` and `url` to the clean
// URL. A partial selection or search text is left alone.
void CleanOmniboxCopy(const PrefService* prefs,
                      GURL* url,
                      std::u16string* text);

}  // namespace eg::clean_links

#endif  // CHROME_BROWSER_EG_CLEAN_LINKS_EG_CLEAN_LINKS_H_
