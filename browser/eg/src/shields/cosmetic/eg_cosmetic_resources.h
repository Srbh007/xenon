// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon cosmetic filters (P3-08), pure logic shared by the browser host, the
// renderer agent and the unit tests: reads adblock-rust's
// UrlSpecificResources JSON, turns hide selectors into one user stylesheet,
// and reads the per-site Shields mode (ShieldsSiteSetting, architecture
// section 4.1). No browser, renderer or Rust dependency.

#ifndef CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_
#define CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

class GURL;

namespace eg::shields {

// Caps so a huge list or page cannot stall the renderer. Why these numbers:
// EasyList + uBO give a few thousand selectors for the busiest sites, and a
// page walk over more elements than this finds no new ad classes.
inline constexpr size_t kMaxHideSelectors = 20000;
inline constexpr size_t kMaxClassIdQueryElements = 5000;
inline constexpr size_t kMaxClassIdBatch = 1000;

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
  // Generic selectors the page excepts (#@#selector).
  std::vector<std::string> exceptions;
  // Scriptlets (##+js(...)) as one script for the page's main world.
  std::string injected_script;
  // $generichide: skip the generic class and id rules.
  bool generichide = false;
};

// Parses the engine's UrlCosmeticResources() JSON. Returns nullopt for an
// empty or malformed string. Procedural filters that need script (for
// example :has-text) are skipped; plain-CSS ones become `style_rules`.
std::optional<EgCosmeticResources> ParseCosmeticResources(
    std::string_view json);

// One CSS rule per selector, so one selector Blink cannot parse does not
// drop the rest. Empty when there is nothing to hide.
std::string BuildHideStylesheet(const std::vector<std::string>& selectors,
                                const std::vector<std::string>& style_rules);

// True when cosmetic filtering should run for a document whose top-level
// site is `top_url`: Shields `enabled` and the site's mode in `sites`
// (eg.shields.sites, keyed by serialized origin) is not "off".
bool ShouldFilterSite(bool enabled,
                      const base::DictValue& sites,
                      const GURL& top_url);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_COSMETIC_EG_COSMETIC_RESOURCES_H_
