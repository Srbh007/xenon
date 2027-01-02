// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/cosmetic/eg_cosmetic_resources.h"

#include <utility>

#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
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

constexpr char kImportant[] = "!important";

// Why one scanner for selectors and declarations: both are pasted into our
// stylesheet, so a comment start, a trailing backslash or an unbalanced
// bracket or quote could swallow or break the rules after it.
// `forbidden` lists characters not allowed outside quotes.
bool IsBalancedCss(std::string_view text, std::string_view forbidden) {
  if (text.empty() || text.find("/*") != std::string_view::npos) {
    return false;
  }
  char quote = 0;
  int parens = 0;
  int brackets = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\\') {
      if (i + 1 == text.size()) {
        return false;  // Trailing backslash escapes what we append.
      }
      ++i;
      continue;
    }
    if (quote) {
      if (c == quote) {
        quote = 0;
      }
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(') {
      ++parens;
    } else if (c == ')') {
      if (--parens < 0) {
        return false;
      }
    } else if (c == '[') {
      ++brackets;
    } else if (c == ']') {
      if (--brackets < 0) {
        return false;
      }
    } else if (forbidden.find(c) != std::string_view::npos) {
      return false;
    }
  }
  return !quote && parens == 0 && brackets == 0;
}

// Adds !important to each declaration of a style() argument, so the page's
// own !important rules cannot undo it. Splits on ';' outside quotes and
// parentheses. Returns "" when the text is unsafe.
std::string ImportantDeclarations(std::string_view style) {
  if (!IsBalancedCss(style, "{}")) {
    return std::string();
  }
  std::vector<std::string_view> parts;
  char quote = 0;
  int parens = 0;
  size_t start = 0;
  for (size_t i = 0; i < style.size(); ++i) {
    const char c = style[i];
    if (c == '\\') {
      ++i;
    } else if (quote) {
      quote = c == quote ? 0 : quote;
    } else if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(') {
      ++parens;
    } else if (c == ')') {
      --parens;
    } else if (c == ';' && parens == 0) {
      parts.push_back(style.substr(start, i - start));
      start = i + 1;
    }
  }
  parts.push_back(style.substr(start));
  std::string out;
  for (std::string_view part : parts) {
    const std::string_view decl =
        base::TrimWhitespaceASCII(part, base::TRIM_ALL);
    if (decl.empty()) {
      continue;
    }
    if (!out.empty()) {
      out += ";";
    }
    out += decl;
    if (!base::EndsWith(decl, kImportant,
                        base::CompareCase::INSENSITIVE_ASCII)) {
      out += " ";
      out += kImportant;
    }
  }
  return out;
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
    if (style) {
      const std::string declarations = ImportantDeclarations(*style);
      if (!declarations.empty()) {
        return *selector + "{" + declarations + "}";
      }
    }
  }
  return std::string();
}

bool IsUsableName(const std::string& name) {
  return !name.empty() && name.size() <= kMaxClassIdNameBytes;
}

// Moves usable names from `queue` to `out` within the count and byte caps.
void TakeNames(std::deque<std::string>& queue,
               std::vector<std::string>& out,
               size_t& bytes) {
  while (!queue.empty() && out.size() < kMaxClassIdBatch) {
    if (!IsUsableName(queue.front())) {
      queue.pop_front();
      continue;
    }
    if (bytes + queue.front().size() > kMaxClassIdBatchBytes) {
      return;  // Stays queued for the next batch.
    }
    bytes += queue.front().size();
    out.push_back(std::move(queue.front()));
    queue.pop_front();
  }
}

void CapNames(std::vector<std::string>& names, size_t& bytes) {
  std::vector<std::string> kept;
  for (std::string& name : names) {
    if (kept.size() >= kMaxClassIdBatch) {
      break;
    }
    if (!IsUsableName(name) || bytes + name.size() > kMaxClassIdBatchBytes) {
      continue;
    }
    bytes += name.size();
    kept.push_back(std::move(name));
  }
  names = std::move(kept);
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

bool IsSafeSelector(std::string_view selector) {
  return IsBalancedCss(selector, "{};");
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

void TakeClassIdBatch(std::deque<std::string>& classes,
                      std::deque<std::string>& ids,
                      std::vector<std::string>& out_classes,
                      std::vector<std::string>& out_ids) {
  size_t bytes = 0;
  TakeNames(classes, out_classes, bytes);
  TakeNames(ids, out_ids, bytes);
}

void CapClassIdBatch(std::vector<std::string>& classes,
                     std::vector<std::string>& ids) {
  size_t bytes = 0;
  CapNames(classes, bytes);
  CapNames(ids, bytes);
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
