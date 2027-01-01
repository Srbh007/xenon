// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/clean_links/eg_clean_links.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace eg::clean_links {

namespace {

// Click ids and mail-campaign ids that only identify the visit for a tracker;
// removing them never changes the page. utm_* is matched by prefix below.
constexpr std::string_view kTrackingParams[] = {
    "_hsenc", "_hsmi", "_openstat", "dclid", "fbclid", "gbraid", "gclid",
    "gclsrc", "igsh", "igshid", "li_fat_id", "mc_cid", "mc_eid", "mkt_tok",
    "msclkid", "oly_anon_id", "oly_enc_id", "rb_clickid", "srsltid", "ttclid",
    "twclid", "vero_conv", "vero_id", "wbraid", "wickedid", "yclid",
};

constexpr std::string_view kUtmPrefix = "utm_";

// Whether the pref allows cleaning. Why a null check: unit tests and early
// startup paths may have no profile prefs.
bool IsEnabled(const PrefService* prefs) {
  return prefs && prefs->GetBoolean(eg::pref_names::kShieldsCleanLinks);
}

}  // namespace

bool IsTrackingParam(std::string_view key) {
  const std::string lower = base::ToLowerASCII(key);
  if (lower.starts_with(kUtmPrefix)) {
    return true;
  }
  return std::ranges::find(kTrackingParams, std::string_view(lower)) !=
         std::end(kTrackingParams);
}

GURL StripTrackingParams(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || !url.has_query()) {
    return url;
  }
  const std::string query(url.query());
  std::vector<std::string_view> kept;
  bool removed = false;
  for (std::string_view part : base::SplitStringPiece(
           query, "&", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    // Why the raw key: the bytes of kept parameters must stay exactly as the
    // site wrote them, so nothing is decoded and re-encoded.
    const std::string_view key = part.substr(0, part.find('='));
    if (IsTrackingParam(key)) {
      removed = true;
    } else {
      kept.push_back(part);
    }
  }
  if (!removed) {
    return url;
  }
  const std::string new_query = base::JoinString(kept, "&");
  GURL::Replacements replacements;
  if (new_query.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(new_query);
  }
  return url.ReplaceComponents(replacements);
}

GURL CleanUrlForCopy(const PrefService* prefs, const GURL& url) {
  return IsEnabled(prefs) ? StripTrackingParams(url) : url;
}

void CleanOmniboxCopy(const PrefService* prefs,
                      GURL* url,
                      std::u16string* text) {
  if (!url || !text || !IsEnabled(prefs)) {
    return;
  }
  // Why parse `text`, not trust `url`: for a partial selection `url` is the
  // omnibox's guess, and rewriting the text would change what was selected.
  const GURL typed(base::UTF16ToUTF8(*text));
  if (!typed.is_valid() || !typed.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  const GURL clean = StripTrackingParams(typed);
  if (clean == typed) {
    return;
  }
  *url = clean;
  *text = base::UTF8ToUTF16(clean.spec());
}

}  // namespace eg::clean_links
