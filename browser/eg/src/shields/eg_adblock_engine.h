// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// EgAdblockEngine (P3-03): one adblock-rust engine behind the adblock-cxx
// binding (shields/rs). It is not thread-safe: the owner creates it, uses it
// and deletes it on one sequence (EgAdblockService's engine task runner), so
// list compiling and match queries never run on the UI thread.

#ifndef CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_ENGINE_H_
#define CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_ENGINE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/sequence_checker.h"
// Why: the generated bridge header also brings in cxx.h (rust::Box).
#include "chrome/browser/eg/shields/rs/src/lib.rs.h"

class GURL;

namespace eg::shields {

// The answer to one network request query.
struct EgAdblockMatch {
  EgAdblockMatch();
  EgAdblockMatch(const EgAdblockMatch&);
  EgAdblockMatch& operator=(const EgAdblockMatch&);
  EgAdblockMatch(EgAdblockMatch&&);
  EgAdblockMatch& operator=(EgAdblockMatch&&);
  ~EgAdblockMatch();

  // A blocking rule matched.
  bool matched = false;
  // The matching rule has $important (exceptions do not apply).
  bool important = false;
  // An exception (@@) rule matched.
  bool has_exception = false;
  // Resource name to serve instead ($redirect), if any.
  std::optional<std::string> redirect;
  // URL with parameters removed ($removeparam), if any.
  std::optional<std::string> rewritten_url;
};

class EgAdblockEngine {
 public:
  // Starts with no rules: every query answers "not matched".
  EgAdblockEngine();
  EgAdblockEngine(const EgAdblockEngine&) = delete;
  EgAdblockEngine& operator=(const EgAdblockEngine&) = delete;
  ~EgAdblockEngine();

  // Replaces the rules with engine data made by Serialize(). Returns false
  // and keeps the current rules when the data is bad or from another
  // adblock-rust version.
  bool LoadSerialized(base::span<const uint8_t> data);

  // Compiles filter-list texts (adblock syntax) into new rules. A list that
  // fails to parse is skipped. Returns false and keeps the current rules only
  // when the engine itself cannot be built.
  bool LoadLists(const std::vector<std::string>& lists);

  // Scriptlet and redirect resources (uBO resources JSON array). Kept across
  // later Load*() calls. Bad JSON gives an empty resource set.
  void UseResources(const std::string& resources_json);

  // Engine data for the cached .dat file.
  std::vector<uint8_t> Serialize();

  // True after a Load*() call succeeded with at least one list.
  bool has_rules() const;

  // Cosmetic resources (P3-08) for a document at `url`: adblock-rust's
  // UrlSpecificResources as JSON (hide_selectors, procedural_actions,
  // exceptions, injected_script with the scriptlets, generichide). Empty
  // when there are no rules or `url` is not http(s).
  std::string UrlCosmeticResources(const GURL& url);

  // Generic hide selectors (P3-08) for the classes and ids a page uses,
  // minus the page's `exceptions`. Empty on a bad input string.
  std::vector<std::string> HiddenClassIdSelectors(
      const std::vector<std::string>& classes,
      const std::vector<std::string>& ids,
      const std::vector<std::string>& exceptions);

  // Should a request for `url`, made by a document at `source_url`, be
  // blocked? `request_type` uses adblock-rust names ("script", "image",
  // "stylesheet", "xmlhttprequest", "sub_frame", "main_frame", "font",
  // "media", "websocket", "ping", "other"). An empty or invalid `source_url`
  // counts as first party.
  EgAdblockMatch Matches(const GURL& url,
                         const GURL& source_url,
                         std::string_view request_type,
                         std::string_view method = "GET");

  // P3-06: the Content-Security-Policy directives that $csp rules add to a
  // document response ("main_frame" or "sub_frame" `request_type`), joined
  // by ", "; empty when no rule applies. Same arguments as Matches().
  std::string GetCspDirectives(const GURL& url,
                               const GURL& source_url,
                               std::string_view request_type,
                               std::string_view method = "GET");

 private:
  void ApplyResources();

  rust::Box<adblock::Engine> engine_;
  std::optional<rust::Box<adblock::BraveCoreResourceStorage>> resources_;
  bool has_rules_ = false;

  SEQUENCE_CHECKER(sequence_checker_);
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_ENGINE_H_
