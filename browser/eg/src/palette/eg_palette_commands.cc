// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The command palette search (build 6, D17). See eg_palette_commands.h.

#include "chrome/browser/eg/palette/eg_palette_commands.h"

#include <algorithm>
#include <utility>

#include "chrome/browser/eg/switcher/eg_switcher_match.h"

namespace eg::palette {

namespace {

// Where a kind sits in the list: actions, pages, profiles, tabs (the
// prototype lists its commands first, then what the user can open).
int KindOrder(PaletteItem::Kind kind) {
  switch (kind) {
    case PaletteItem::Kind::kAction:
      return 0;
    case PaletteItem::Kind::kPage:
      return 1;
    case PaletteItem::Kind::kProfile:
      return 2;
    case PaletteItem::Kind::kTab:
      return 3;
  }
  return 3;
}

}  // namespace

PaletteItem::PaletteItem() = default;
PaletteItem::PaletteItem(Kind kind,
                         std::u16string title,
                         std::u16string hint,
                         std::u16string shortcut,
                         std::string id)
    : kind(kind),
      title(std::move(title)),
      hint(std::move(hint)),
      shortcut(std::move(shortcut)),
      id(std::move(id)) {}
PaletteItem::PaletteItem(const PaletteItem&) = default;
PaletteItem& PaletteItem::operator=(const PaletteItem&) = default;
PaletteItem::PaletteItem(PaletteItem&&) = default;
PaletteItem& PaletteItem::operator=(PaletteItem&&) = default;
PaletteItem::~PaletteItem() = default;

std::vector<PaletteItem> FilterPaletteItems(const std::vector<PaletteItem>& all,
                                            std::u16string_view query,
                                            size_t max) {
  // Why put the rows in kind order first: RankMatches keeps the input order
  // inside each rank, so this gives "best rank, then actions first".
  std::vector<size_t> by_kind(all.size());
  for (size_t i = 0; i < all.size(); ++i) {
    by_kind[i] = i;
  }
  std::ranges::stable_sort(by_kind, [&all](size_t a, size_t b) {
    return KindOrder(all[a].kind) < KindOrder(all[b].kind);
  });

  std::vector<switcher::MatchCandidate> candidates;
  candidates.reserve(by_kind.size());
  for (size_t index : by_kind) {
    candidates.push_back({all[index].title, all[index].hint});
  }

  std::vector<PaletteItem> result;
  for (size_t ranked : switcher::RankMatches(candidates, query)) {
    if (result.size() >= max) {
      break;
    }
    result.push_back(all[by_kind[ranked]]);
  }
  return result;
}

}  // namespace eg::palette
