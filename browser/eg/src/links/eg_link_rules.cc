// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/links/eg_link_rules.h"

#include <algorithm>
#include <utility>

#include "base/strings/string_util.h"
#include "url/gurl.h"

namespace eg::links {

namespace {

inline constexpr std::string_view kWildcardPrefix = "*.";

// A host made of non-empty labels of [a-z0-9-_]. Punycode hosts pass as is;
// a Unicode pattern is rejected, since GURL hosts are always ASCII.
bool IsValidHost(std::string_view host) {
  if (host.empty() || host.front() == '.' || host.back() == '.' ||
      host.find("..") != std::string_view::npos) {
    return false;
  }
  return std::all_of(host.begin(), host.end(), [](char c) {
    return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-' ||
           c == '_' || c == '.';
  });
}

int CountLabels(std::string_view host) {
  return static_cast<int>(std::count(host.begin(), host.end(), '.')) + 1;
}

std::string_view StripTrailingDot(std::string_view host) {
  if (!host.empty() && host.back() == '.') {
    host.remove_suffix(1);
  }
  return host;
}

}  // namespace

std::string NormalizePattern(std::string_view pattern) {
  std::string lower =
      base::ToLowerASCII(base::TrimWhitespaceASCII(pattern, base::TRIM_ALL));
  std::string_view view = StripTrailingDot(lower);
  std::string_view host = view;
  if (base::StartsWith(view, kWildcardPrefix)) {
    host = view.substr(kWildcardPrefix.size());
  }
  if (!IsValidHost(host)) {
    return std::string();
  }
  return std::string(view);
}

std::vector<LinkRule> ParseLinkRules(const base::Value::List& list) {
  std::vector<LinkRule> rules;
  for (const base::Value& value : list) {
    if (rules.size() >= kMaxLinkRules) {
      break;
    }
    const base::Value::Dict* dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* pattern = dict->FindString(kRulePatternKey);
    const std::string* profile_id = dict->FindString(kRuleProfileIdKey);
    if (!pattern || !profile_id || profile_id->empty()) {
      continue;
    }
    LinkRule rule;
    rule.pattern = NormalizePattern(*pattern);
    if (rule.pattern.empty()) {
      continue;
    }
    rule.eg_profile_id = *profile_id;
    if (const std::string* id = dict->FindString(kRuleIdKey)) {
      rule.id = *id;
    }
    // Why default true: a rule written without the flag was meant to work.
    rule.enabled = dict->FindBool(kRuleEnabledKey).value_or(true);
    rules.push_back(std::move(rule));
  }
  return rules;
}

int MatchScore(std::string_view pattern, std::string_view host) {
  if (pattern.empty() || host.empty()) {
    return 0;
  }
  if (base::StartsWith(pattern, kWildcardPrefix)) {
    std::string_view domain = pattern.substr(kWildcardPrefix.size());
    // Why the apex matches too: "*.electroglobal.in" is read by people as
    // "electroglobal.in and everything under it".
    bool matches = host == domain ||
                   (host.size() > domain.size() &&
                    base::EndsWith(host, domain) &&
                    host[host.size() - domain.size() - 1] == '.');
    return matches ? CountLabels(domain) * 2 : 0;
  }
  return host == pattern ? CountLabels(pattern) * 2 + 1 : 0;
}

std::string FindProfileIdForUrl(const std::vector<LinkRule>& rules,
                                const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  std::string host = base::ToLowerASCII(url.host());
  std::string_view host_view = StripTrailingDot(host);
  const LinkRule* best = nullptr;
  int best_score = 0;
  for (const LinkRule& rule : rules) {
    if (!rule.enabled) {
      continue;
    }
    int score = MatchScore(rule.pattern, host_view);
    // Why strictly greater: on a tie the earlier rule in the list wins.
    if (score > best_score) {
      best = &rule;
      best_score = score;
    }
  }
  return best ? best->eg_profile_id : std::string();
}

}  // namespace eg::links
