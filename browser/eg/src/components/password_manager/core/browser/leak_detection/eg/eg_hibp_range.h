// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) leaked-password check (P5-04, F28): the pure parts of the
// Have I Been Pwned "range" lookup (k-anonymity). Only the first 5 hex
// characters of the password's SHA-1 leave the PC; the server answers with
// every known suffix for that prefix and the match is made here.

#ifndef COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_RANGE_H_
#define COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_RANGE_H_

#include <cstddef>
#include <string>
#include <string_view>

#include "url/gurl.h"

namespace eg::passwords {

// The host is in docs/architecture.md section 8 and
// tests/network/allowlist.json.
inline constexpr char kHibpRangeUrlPrefix[] =
    "https://api.pwnedpasswords.com/range/";
inline constexpr size_t kHibpPrefixLength = 5;
inline constexpr size_t kHibpSuffixLength = 35;

// SHA-1 of the password as 40 uppercase hex characters, split into the
// 5-character prefix that is sent and the 35-character suffix that is not.
struct HibpHash {
  std::string prefix;
  std::string suffix;
};

// Why UTF-8: HIBP hashes the UTF-8 bytes of each leaked password.
HibpHash HashPasswordForHibp(std::string_view utf8_password);

// The range URL for `prefix` (5 uppercase hex characters).
GURL HibpRangeUrl(std::string_view prefix);

// True when `body` (lines "SUFFIX:COUNT", CRLF or LF) lists `suffix` with a
// count above 0. Why the count: with the Add-Padding header the server adds
// fake rows with count 0, so the reply size does not hint at the prefix.
bool HibpRangeContains(std::string_view body, std::string_view suffix);

}  // namespace eg::passwords

#endif  // COMPONENTS_PASSWORD_MANAGER_CORE_BROWSER_LEAK_DETECTION_EG_EG_HIBP_RANGE_H_
