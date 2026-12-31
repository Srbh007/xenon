// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) link rules (P2-09, DM7): a rule maps a domain pattern to a
// profile, so a link opened from another app lands in the right profile.
// Pure logic only (no prefs service, no profiles), so it is unit tested
// without a browser. LinkRule fields: docs/architecture.md section 4.1.

#ifndef CHROME_BROWSER_EG_LINKS_EG_LINK_RULES_H_
#define CHROME_BROWSER_EG_LINKS_EG_LINK_RULES_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

class GURL;

namespace eg::links {

// Architecture section 4.1: at most 200 rules; extra entries are ignored.
inline constexpr size_t kMaxLinkRules = 200;

// Keys of one LinkRule dict inside Local State eg.link_rules.
inline constexpr char kRuleIdKey[] = "id";
inline constexpr char kRulePatternKey[] = "pattern";
inline constexpr char kRuleProfileIdKey[] = "eg_profile_id";
inline constexpr char kRuleEnabledKey[] = "enabled";
inline constexpr char kRuleCreatedAtKey[] = "created_at";

struct LinkRule {
  std::string id;
  // Normalized: lowercase, no trailing dot. Either "host.example" (that host
  // only) or "*.host.example" (that host and every subdomain).
  std::string pattern;
  std::string eg_profile_id;
  bool enabled = true;
};

// Lowercases `pattern`, drops one trailing dot and checks its shape. Returns
// an empty string for a pattern that can't be a host rule (a scheme, a path,
// a port, a bare "*", a "*" anywhere but a leading "*.").
std::string NormalizePattern(std::string_view pattern);

// Reads the eg.link_rules list. Skips entries that are not dicts, have an
// invalid pattern or no profile id. Keeps list order (first wins a tie).
std::vector<LinkRule> ParseLinkRules(const base::Value::List& list);

// Returns how specific `pattern` is for `host` (both normalized), or 0 when
// it doesn't match. More labels score higher; for the same labels an exact
// host beats a wildcard, so "mail.google.com" beats "*.mail.google.com".
int MatchScore(std::string_view pattern, std::string_view host);

// Returns the eg_profile_id of the most specific enabled rule matching the
// host of `url`, or an empty string. Only http and https links match.
std::string FindProfileIdForUrl(const std::vector<LinkRule>& rules,
                                const GURL& url);

}  // namespace eg::links

#endif  // CHROME_BROWSER_EG_LINKS_EG_LINK_RULES_H_
