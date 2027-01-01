// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), pure logic shared by the browser host, the
// renderer agent and the unit tests: reads adblock-rust's
// UrlSpecificResources JSON, turns hide selectors into one user stylesheet,
// caps the class and id batches a page sends, and reads the per-site Shields
// mode (ShieldsSiteSetting, architecture section 4.1). No browser, renderer
// or Rust dependency.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_

#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

class GURL;

namespace eg::shields {

// Caps so a huge list or page cannot stall the renderer or the browser. Why
// these numbers: EasyList + uBO give a few thousand selectors for the
// busiest sites; real class and id names are far below 256 bytes; a page
// walk over more than 5000 elements finds no new ad classes.
inline constexpr size_t kMaxHideSelectors = 20000;
inline constexpr size_t kMaxClassIdQueryElements = 5000;
// One GetHiddenClassIdSelectors() batch: at most 1000 classes and 1000 ids,
// each at most 256 bytes, at most 64 KB in all.
inline constexpr size_t kMaxClassIdBatch = 1000;
inline constexpr size_t kMaxClassIdNameBytes = 256;
inline constexpr size_t kMaxClassIdBatchBytes = 64 * 1024;

// The cosmetic work for one document.
struct EgCosmeticResources {
  EgCosmeticResources();
  EgCosmeticResources(const EgCosmeticResources&);
  EgCosmeticResources& operator=(const EgCosmeticResources&);
  EgCosmeticResources(EgCosmeticResources&&);
  EgCosmeticResources& operator=(EgCosmeticResources&&);
  ~EgCosmeticResources();

  // Selectors to hide (##selector).
  std::vector<std::string> hide_selectors;
  // Full CSS rules from procedural filters that are plain CSS
  // (##selector:style(...) and ##selector:remove()).
  std::vector<std::string> style_rules;
  // Generic selectors the page excepts (#@#selector). Used by the browser
  // host only; the renderer never sends them back.
  std::vector<std::string> exceptions;
  // Scriptlets (##+js(...)) as one script for the page's main world.
  std::string injected_script;
  // $generichide: skip the generic class and id rules.
  bool generichide = false;
};

// Parses the engine's UrlCosmeticResources() JSON. Returns nullopt for an
// empty or malformed string. Procedural filters that need script (for
// example :has-text) are skipped; plain-CSS ones become `style_rules`, with
// !important on every declaration of a style().
std::optional<EgCosmeticResources> ParseCosmeticResources(
    std::string_view json);

// True for a selector that is safe to paste into a stylesheet: no braces or
// semicolon, no comment start, no trailing backslash, and balanced
// parentheses, brackets and quotes.
bool IsSafeSelector(std::string_view selector);

// One CSS rule per selector, so one selector Blink cannot parse does not
// drop the rest. Unsafe selectors are skipped. Empty when nothing to hide.
std::string BuildHideStylesheet(const std::vector<std::string>& selectors,
                                const std::vector<std::string>& style_rules);

// Takes the next batch from the front of `classes` and `ids` (queues of
// names not sent before): names that are empty or longer than
// kMaxClassIdNameBytes are dropped; at most kMaxClassIdBatch of each and
// kMaxClassIdBatchBytes in all are taken; the rest stay queued.
void TakeClassIdBatch(std::deque<std::string>& classes,
                      std::deque<std::string>& ids,
                      std::vector<std::string>& out_classes,
                      std::vector<std::string>& out_ids);

// The browser's check of one batch from a renderer: the same limits as
// TakeClassIdBatch(); anything past them is dropped.
void CapClassIdBatch(std::vector<std::string>& classes,
                     std::vector<std::string>& ids);

// True when cosmetic filtering should run for a document whose top-level
// site is `top_url`: Shields `enabled` and the site's mode in `sites`
// (eg.shields.sites, keyed by serialized origin) is not "off".
bool ShouldFilterSite(bool enabled,
                      const base::DictValue& sites,
                      const GURL& top_url);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_
