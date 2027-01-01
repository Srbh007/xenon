// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/password_manager/core/browser/leak_detection/eg/eg_hibp_range.h"

#include <cstdint>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "crypto/hash.h"

namespace eg::passwords {

HibpHash HashPasswordForHibp(std::string_view utf8_password) {
  // Why SHA-1: it is the hash the HIBP range API is keyed on; it is not used
  // for any security decision here, only to look up a public list.
  const std::vector<uint8_t> digest =
      crypto::hash::Hash(crypto::hash::kSha1, utf8_password);
  const std::string hex = base::HexEncode(digest);  // Uppercase.
  return HibpHash{hex.substr(0, kHibpPrefixLength),
                  hex.substr(kHibpPrefixLength)};
}

GURL HibpRangeUrl(std::string_view prefix) {
  return GURL(base::StrCat({kHibpRangeUrlPrefix, prefix}));
}

bool HibpRangeContains(std::string_view body, std::string_view suffix) {
  if (suffix.size() != kHibpSuffixLength) {
    return false;
  }
  // Why TRIM_WHITESPACE: the server ends lines with CRLF.
  for (std::string_view line : base::SplitStringPiece(
           body, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t colon = line.find(':');
    if (colon == std::string_view::npos) {
      continue;
    }
    if (!base::EqualsCaseInsensitiveASCII(
            base::TrimWhitespaceASCII(line.substr(0, colon), base::TRIM_ALL),
            suffix)) {
      continue;
    }
    uint64_t count = 0;
    return base::StringToUint64(
               base::TrimWhitespaceASCII(line.substr(colon + 1),
                                         base::TRIM_ALL),
               &count) &&
           count > 0;
  }
  return false;
}

}  // namespace eg::passwords
