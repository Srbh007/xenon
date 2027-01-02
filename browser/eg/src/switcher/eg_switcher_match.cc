// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ranking for the quick profile switcher (P2-17). See eg_switcher_match.h.

#include "chrome/browser/eg/switcher/eg_switcher_match.h"

#include <array>
#include <optional>

#include "base/i18n/case_conversion.h"
#include "base/strings/string_util.h"

namespace eg::switcher {

namespace {

// Tiers, best first (see RankMatches in the header).
enum Tier : size_t {
  kNamePrefix = 0,
  kNameWordPrefix,
  kGroupPrefix,
  kNameContains,
  kGroupContains,
  kTierCount,
};

// Why these separators: profile names are typed by people ("Work - Office",
// "client_acme", "shop.online"), so any of them starts a new word.
bool IsWordSeparator(char16_t c) {
  return c == u' ' || c == u'-' || c == u'_' || c == u'.' || c == u'/' ||
         c == u'(' || c == u'&' || c == u',';
}

// True when `needle` starts `text` or starts a word inside it.
bool StartsAnyWord(std::u16string_view text, std::u16string_view needle) {
  for (size_t pos = text.find(needle); pos != std::u16string_view::npos;
       pos = text.find(needle, pos + 1)) {
    if (pos == 0 || IsWordSeparator(text[pos - 1])) {
      return true;
    }
  }
  return false;
}

// The best tier `candidate` reaches for the folded `query`, or nullopt when
// it does not match at all.
std::optional<Tier> BestTier(const MatchCandidate& candidate,
                             std::u16string_view query) {
  // Why FoldCase: it is locale independent, so "İ" and "i" never depend on
  // the Windows display language.
  const std::u16string name = base::i18n::FoldCase(candidate.name);
  const std::u16string group = base::i18n::FoldCase(candidate.group);
  const std::u16string_view name_view(name);
  const std::u16string_view group_view(group);
  if (name_view.starts_with(query)) {
    return kNamePrefix;
  }
  if (StartsAnyWord(name_view, query)) {
    return kNameWordPrefix;
  }
  if (StartsAnyWord(group_view, query)) {
    return kGroupPrefix;
  }
  if (name_view.find(query) != std::u16string_view::npos) {
    return kNameContains;
  }
  if (group_view.find(query) != std::u16string_view::npos) {
    return kGroupContains;
  }
  return std::nullopt;
}

}  // namespace

std::vector<size_t> RankMatches(const std::vector<MatchCandidate>& candidates,
                                std::u16string_view query) {
  std::u16string trimmed;
  base::TrimWhitespace(query, base::TRIM_ALL, &trimmed);
  const std::u16string folded = base::i18n::FoldCase(trimmed);

  std::vector<size_t> ranked;
  ranked.reserve(candidates.size());
  if (folded.empty()) {
    for (size_t i = 0; i < candidates.size(); ++i) {
      ranked.push_back(i);
    }
    return ranked;
  }

  // Why buckets, not a sort: a bucket per tier keeps the input order inside
  // each tier for free, and there are at most a few dozen profiles.
  std::array<std::vector<size_t>, kTierCount> buckets;
  for (size_t i = 0; i < candidates.size(); ++i) {
    if (const std::optional<Tier> tier = BestTier(candidates[i], folded)) {
      buckets[*tier].push_back(i);
    }
  }
  for (const std::vector<size_t>& bucket : buckets) {
    ranked.insert(ranked.end(), bucket.begin(), bucket.end());
  }
  return ranked;
}

}  // namespace eg::switcher
