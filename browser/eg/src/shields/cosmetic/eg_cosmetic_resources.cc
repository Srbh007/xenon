// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"

#include <utility>

#include "base/json/json_reader.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::shields {

namespace {

// Keys of adblock-rust's UrlSpecificResources (cosmetic_filter_cache.rs).
constexpr char kHideSelectorsKey[] = "hide_selectors";
constexpr char kProceduralActionsKey[] = "procedural_actions";
constexpr char kExceptionsKey[] = "exceptions";
constexpr char kInjectedScriptKey[] = "injected_script";
constexpr char kGenerichideKey[] = "generichide";

// ShieldsSiteSetting (architecture section 4.1).
constexpr char kSiteModeKey[] = "mode";
constexpr char kSiteModeOff[] = "off";

// Why: a selector is pasted into a stylesheet; braces or a semicolon would
// let one bad list line end our rule and start another.
bool IsSafeSelector(std::string_view selector) {
  return !selector.empty() &&
         selector.find_first_of("{};") == std::string_view::npos;
}

// Why: a style() argument is pasted as declarations; braces would escape
// the rule.
bool IsSafeDeclarations(std::string_view style) {
  return !style.empty() && style.find_first_of("{}") == std::string_view::npos;
}

void AppendStrings(const base::ListValue* list,
                   size_t cap,
                   std::vector<std::string>& out) {
  if (!list) {
    return;
  }
  for (const base::Value& value : *list) {
    if (out.size() >= cap) {
      return;
    }
    const std::string* text = value.GetIfString();
    if (text && !text->empty()) {
      out.push_back(*text);
    }
  }
}

// Turns one procedural filter (adblock-rust ProceduralOrActionFilter as
// JSON) into a CSS rule when it is plain CSS: a single css-selector step and
// no action, style() or remove(). Returns "" for anything that needs script.
std::string ProceduralToCssRule(std::string_view json) {
  std::optional<base::DictValue> filter =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!filter) {
    return std::string();
  }
  const base::ListValue* steps = filter->FindList("selector");
  if (!steps || steps->size() != 1 || !steps->front().is_dict()) {
    return std::string();
  }
  const base::DictValue& step = steps->front().GetDict();
  const std::string* type = step.FindString("type");
  const std::string* selector = step.FindString("arg");
  if (!type || *type != "css-selector" || !selector ||
      !IsSafeSelector(*selector)) {
    return std::string();
  }
  const base::DictValue* action = filter->FindDict("action");
  if (!action) {
    return *selector + "{display:none !important}";
  }
  const std::string* action_type = action->FindString("type");
  if (!action_type) {
    return std::string();
  }
  if (*action_type == "remove") {
    // Why display:none: removing the node needs script; hiding it is what
    // the user sees and is safe to do from CSS.
    return *selector + "{display:none !important}";
  }
  if (*action_type == "style") {
    const std::string* style = action->FindString("arg");
    if (style && IsSafeDeclarations(*style)) {
      return *selector + "{" + *style + "}";
    }
  }
  return std::string();
}

}  // namespace

EgCosmeticResources::EgCosmeticResources() = default;
EgCosmeticResources::EgCosmeticResources(const EgCosmeticResources&) = default;
EgCosmeticResources& EgCosmeticResources::operator=(
    const EgCosmeticResources&) = default;
EgCosmeticResources::EgCosmeticResources(EgCosmeticResources&&) = default;
EgCosmeticResources& EgCosmeticResources::operator=(EgCosmeticResources&&) =
    default;
EgCosmeticResources::~EgCosmeticResources() = default;

std::optional<EgCosmeticResources> ParseCosmeticResources(
    std::string_view json) {
  if (json.empty()) {
    return std::nullopt;
  }
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!dict) {
    return std::nullopt;
  }
  EgCosmeticResources resources;
  AppendStrings(dict->FindList(kHideSelectorsKey), kMaxHideSelectors,
                resources.hide_selectors);
  AppendStrings(dict->FindList(kExceptionsKey), kMaxHideSelectors,
                resources.exceptions);
  if (const base::ListValue* actions = dict->FindList(kProceduralActionsKey)) {
    for (const base::Value& action : *actions) {
      if (resources.style_rules.size() >= kMaxHideSelectors) {
        break;
      }
      const std::string* text = action.GetIfString();
      if (!text) {
        continue;
      }
      std::string rule = ProceduralToCssRule(*text);
      if (!rule.empty()) {
        resources.style_rules.push_back(std::move(rule));
      }
    }
  }
  if (const std::string* script = dict->FindString(kInjectedScriptKey)) {
    resources.injected_script = *script;
  }
  resources.generichide = dict->FindBool(kGenerichideKey).value_or(false);
  return resources;
}

std::string BuildHideStylesheet(const std::vector<std::string>& selectors,
                                const std::vector<std::string>& style_rules) {
  std::string css;
  for (const std::string& selector : selectors) {
    if (IsSafeSelector(selector)) {
      css += selector;
      css += "{display:none !important}\n";
    }
  }
  // Why no check here: ProceduralToCssRule() only builds checked rules.
  for (const std::string& rule : style_rules) {
    css += rule;
    css += "\n";
  }
  return css;
}

bool ShouldFilterSite(bool enabled,
                      const base::DictValue& sites,
                      const GURL& top_url) {
  if (!enabled || !top_url.is_valid() || !top_url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  const base::DictValue* site =
      sites.FindDict(url::Origin::Create(top_url).Serialize());
  if (!site) {
    return true;
  }
  const std::string* mode = site->FindString(kSiteModeKey);
  return !mode || *mode != kSiteModeOff;
}

}  // namespace eg::shields
