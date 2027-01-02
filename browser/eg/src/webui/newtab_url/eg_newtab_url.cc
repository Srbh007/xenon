// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/newtab_url/eg_newtab_url.h"

#include "base/strings/strcat.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "content/public/common/url_constants.h"
#include "url/url_constants.h"

namespace eg::newtab_url {

GURL GetEgNewTabUrl() {
  return GURL(base::StrCat({content::kChromeUIScheme,
                            url::kStandardSchemeSeparator,
                            eg::webui::kNewTabHost, "/"}));
}

bool IsEgNewTabUrl(const GURL& url) {
  return url.is_valid() && url.SchemeIs(content::kChromeUIScheme) &&
         url.host() == eg::webui::kNewTabHost;
}

bool IsEgNewTabOrigin(const url::Origin& origin) {
  return !origin.opaque() && origin.scheme() == content::kChromeUIScheme &&
         origin.host() == eg::webui::kNewTabHost;
}

}  // namespace eg::newtab_url
