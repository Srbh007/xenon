// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) command palette model (build 6, R8, D17): one row of the Ctrl+K
// palette and the search over the rows. Pure logic only (no browser, no UI),
// so it is unit tested without a browser; the dialog (eg_command_palette.cc)
// builds the rows and runs the one picked.

#ifndef CHROME_BROWSER_EG_PALETTE_EG_PALETTE_COMMANDS_H_
#define CHROME_BROWSER_EG_PALETTE_EG_PALETTE_COMMANDS_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace eg::palette {

// How many rows the palette shows at most.
inline constexpr size_t kMaxPaletteRows = 8;

struct PaletteItem {
  // The contract order; the palette lists actions first (see
  // FilterPaletteItems).
  enum class Kind { kPage, kProfile, kTab, kAction };

  PaletteItem();
  PaletteItem(Kind kind,
              std::u16string title,
              std::u16string hint,
              std::u16string shortcut,
              std::string id);
  PaletteItem(const PaletteItem&);
  PaletteItem& operator=(const PaletteItem&);
  PaletteItem(PaletteItem&&);
  PaletteItem& operator=(PaletteItem&&);
  ~PaletteItem();

  Kind kind = Kind::kAction;
  // The row's main text, such as "Free memory now" or a tab title.
  std::u16string title;
  // The smaller second line, such as a tab's host; searched as well.
  std::u16string hint;
  // A key shown in a chip at the end of the row ("Ctrl+Shift+M"), or empty.
  std::u16string shortcut;
  // What the dialog runs for this row ("action:free-memory", "page:memory",
  // "profile:3", "tab:12"); never shown.
  std::string id;
};

// The rows of `all` that match `query`, at most `max`. Matching ignores case
// and surrounding spaces and looks at the title and the hint (the quick
// switcher's ranking, eg::switcher::RankMatches: title starts with the
// query, a word of the title starts with it, a word of the hint does, the
// title contains it, the hint contains it). Inside one rank, and for an
// empty query (which matches every row), rows come in kind order: actions,
// pages, profiles, tabs; inside one kind the order of `all` is kept.
std::vector<PaletteItem> FilterPaletteItems(const std::vector<PaletteItem>& all,
                                            std::u16string_view query,
                                            size_t max = kMaxPaletteRows);

}  // namespace eg::palette

#endif  // CHROME_BROWSER_EG_PALETTE_EG_PALETTE_COMMANDS_H_
