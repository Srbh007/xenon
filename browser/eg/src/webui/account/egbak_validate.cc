// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/egbak_validate.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "base/uuid.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace eg::backup {

namespace {

namespace pn = eg::pref_names;

// Architecture 4.1 limits.
constexpr size_t kMaxProfiles = 64;
constexpr size_t kMaxGroupChars = 32;
constexpr int kIconCount = 40;
constexpr size_t kMaxSearchIdChars = 64;
constexpr size_t kMaxLinkRules = 200;
// A DNS name is at most 253 characters; "*." adds two.
constexpr size_t kMaxPatternChars = 255;
// Same cap as the shields page and the Shields service (lanes 8, 14).
constexpr size_t kMaxShieldsSites = 5000;
constexpr size_t kMaxToolbarButtons = 16;
constexpr size_t kMaxButtonIdChars = 32;
constexpr size_t kMaxTimeChars = 32;

// eg.link_rules entry keys (eg_link_rules.h; that target is private).
constexpr char kRuleId[] = "id";
constexpr char kRulePattern[] = "pattern";
constexpr char kRuleProfileId[] = "eg_profile_id";
constexpr char kRuleEnabled[] = "enabled";
constexpr char kRuleCreatedAt[] = "created_at";
// ShieldsSiteSetting keys.
constexpr char kSiteMode[] = "mode";
constexpr char kSiteUpdatedAt[] = "updated_at";

bool IsUuid(std::string_view text) {
  return base::Uuid::ParseLowercase(text).is_valid();
}

// Characters, not bytes, and only valid UTF-8.
bool CharsAtMost(std::string_view text, size_t max) {
  std::optional<size_t> count = base::CountUnicodeCharacters(text, max + 1);
  return count && *count <= max;
}

bool OneOf(const base::Value& value,
           std::initializer_list<std::string_view> allowed) {
  return value.is_string() &&
         std::ranges::find(allowed, std::string_view(value.GetString())) !=
             allowed.end();
}

std::optional<base::Value> IntIn(const base::Value& value, int min, int max) {
  if (!value.is_int() || value.GetInt() < min || value.GetInt() > max) {
    return std::nullopt;
  }
  return value.Clone();
}

std::optional<base::Value> Bool(const base::Value& value) {
  return value.is_bool() ? std::optional<base::Value>(value.Clone())
                         : std::nullopt;
}

// A time as the pages write it: a number, or a short string of digits.
bool IsTimeValue(const base::Value& value) {
  if (value.is_int() || value.is_double()) {
    return true;
  }
  return value.is_string() && !value.GetString().empty() &&
         value.GetString().size() <= kMaxTimeChars &&
         std::ranges::all_of(value.GetString(), base::IsAsciiDigit<char>);
}

// A link-rule host pattern: "host" or "*.host", lowercase labels of
// [a-z0-9-_]. Same shape eg_link_rules.cc NormalizePattern() accepts; the
// links code normalizes again when it reads the list.
bool IsRulePattern(std::string_view pattern) {
  if (pattern.empty() || pattern.size() > kMaxPatternChars) {
    return false;
  }
  std::string_view host =
      pattern.starts_with("*.") ? pattern.substr(2) : pattern;
  if (host.empty() || host.front() == '.' || host.back() == '.' ||
      host.find("..") != std::string_view::npos) {
    return false;
  }
  return std::ranges::all_of(host, [](char c) {
    return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-' ||
           c == '_' || c == '.';
  });
}

std::optional<base::Value> CleanProfileMetaDict(const base::Value& value) {
  const base::DictValue* in = value.GetIfDict();
  if (!in) {
    return std::nullopt;
  }
  base::DictValue out;
  size_t kept_profiles = 0;
  for (const auto [id, meta_value] : *in) {
    const base::DictValue* meta = meta_value.GetIfDict();
    if (!IsUuid(id) || !meta || kept_profiles >= kMaxProfiles) {
      continue;
    }
    base::DictValue clean;
    if (const std::string* color = meta->FindString(kMetaColor);
        color && IsHexColor(*color)) {
      clean.Set(kMetaColor, *color);
    }
    if (const std::string* group = meta->FindString(kMetaGroup);
        group && CharsAtMost(*group, kMaxGroupChars)) {
      clean.Set(kMetaGroup, *group);
    }
    if (std::optional<int> icon = meta->FindInt(kMetaIcon);
        icon && *icon >= 0 && *icon < kIconCount) {
      clean.Set(kMetaIcon, *icon);
    }
    if (std::optional<bool> lock = meta->FindBool(kMetaLockWithHello)) {
      clean.Set(kMetaLockWithHello, *lock);
    }
    if (std::optional<bool> startup = meta->FindBool(kMetaOpenAtStartup)) {
      clean.Set(kMetaOpenAtStartup, *startup);
    }
    if (const std::string* search = meta->FindString(kMetaDefaultSearch);
        search && search->size() <= kMaxSearchIdChars &&
        std::ranges::all_of(*search, [](char c) {
          return base::IsAsciiAlphaNumeric(c) || c == '_' || c == '-' ||
                 c == '.';
        })) {
      clean.Set(kMetaDefaultSearch, *search);
    }
    out.Set(id, std::move(clean));
    ++kept_profiles;
  }
  return base::Value(std::move(out));
}

std::optional<base::DictValue> CleanLinkRule(const base::Value& value) {
  const base::DictValue* in = value.GetIfDict();
  if (!in) {
    return std::nullopt;
  }
  const std::string* id = in->FindString(kRuleId);
  const std::string* pattern = in->FindString(kRulePattern);
  const std::string* profile_id = in->FindString(kRuleProfileId);
  if (!id || !IsUuid(*id) || !pattern || !IsRulePattern(*pattern) ||
      !profile_id || !IsUuid(*profile_id)) {
    return std::nullopt;
  }
  base::DictValue out;
  out.Set(kRuleId, *id);
  out.Set(kRulePattern, *pattern);
  out.Set(kRuleProfileId, *profile_id);
  out.Set(kRuleEnabled, in->FindBool(kRuleEnabled).value_or(true));
  if (const base::Value* created = in->Find(kRuleCreatedAt);
      created && IsTimeValue(*created)) {
    out.Set(kRuleCreatedAt, created->Clone());
  }
  return out;
}

std::optional<base::Value> CleanLinkRules(const base::Value& value) {
  const base::ListValue* in = value.GetIfList();
  if (!in) {
    return std::nullopt;
  }
  base::ListValue out;
  std::set<std::string> ids;
  for (const base::Value& entry : *in) {
    if (out.size() >= kMaxLinkRules) {
      break;
    }
    std::optional<base::DictValue> rule = CleanLinkRule(entry);
    if (rule && ids.insert(*rule->FindString(kRuleId)).second) {
      out.Append(std::move(*rule));
    }
  }
  return base::Value(std::move(out));
}

std::optional<base::Value> CleanShieldsSites(const base::Value& value) {
  const base::DictValue* in = value.GetIfDict();
  if (!in) {
    return std::nullopt;
  }
  base::DictValue out;
  for (const auto [origin, setting_value] : *in) {
    if (out.size() >= kMaxShieldsSites) {
      break;
    }
    const GURL url(origin);
    const base::DictValue* setting = setting_value.GetIfDict();
    // Why Serialize() == key: the key must already be a bare origin.
    if (!setting || !url.is_valid() ||
        !(url.SchemeIs(url::kHttpsScheme) || url.SchemeIs(url::kHttpScheme)) ||
        url::Origin::Create(url).Serialize() != origin) {
      continue;
    }
    const base::Value* mode = setting->Find(kSiteMode);
    if (!mode || !OneOf(*mode, {pn::kShieldsModeStandard,
                                pn::kShieldsModeStrict, pn::kShieldsModeOff})) {
      continue;
    }
    base::DictValue clean;
    clean.Set(kSiteMode, mode->Clone());
    if (const base::Value* updated = setting->Find(kSiteUpdatedAt);
        updated && IsTimeValue(*updated)) {
      clean.Set(kSiteUpdatedAt, updated->Clone());
    }
    out.Set(origin, std::move(clean));
  }
  return base::Value(std::move(out));
}

std::optional<base::Value> CleanToolbarButtons(const base::Value& value) {
  const base::ListValue* in = value.GetIfList();
  if (!in || in->size() > kMaxToolbarButtons) {
    return std::nullopt;
  }
  std::set<std::string> seen;
  for (const base::Value& button : *in) {
    if (!button.is_string() || button.GetString().empty() ||
        button.GetString().size() > kMaxButtonIdChars ||
        !std::ranges::all_of(button.GetString(),
                             [](char c) {
                               return base::IsAsciiLower(c) || c == '_';
                             }) ||
        !seen.insert(button.GetString()).second) {
      return std::nullopt;
    }
  }
  return value.Clone();
}

std::optional<base::Value> CleanSyncTypes(const base::Value& value) {
  const base::ListValue* in = value.GetIfList();
  if (!in) {
    return std::nullopt;
  }
  base::ListValue out;
  std::set<std::string> seen;
  for (const base::Value& type : *in) {
    if (OneOf(type, {pn::kSyncTypePasswords, pn::kSyncTypeBookmarks,
                     pn::kSyncTypeSettings, pn::kSyncTypeLinkRules}) &&
        seen.insert(type.GetString()).second) {
      out.Append(type.Clone());
    }
  }
  return base::Value(std::move(out));
}

std::optional<base::Value> IfOneOf(
    const base::Value& value,
    std::initializer_list<std::string_view> allowed) {
  return OneOf(value, allowed) ? std::optional<base::Value>(value.Clone())
                               : std::nullopt;
}

}  // namespace

int ShieldsRank(const base::Value& setting) {
  const base::DictValue* dict = setting.GetIfDict();
  const std::string* mode = dict ? dict->FindString(kSiteMode) : nullptr;
  if (!mode) {
    return -1;
  }
  if (*mode == pn::kShieldsModeOff) {
    return 0;
  }
  if (*mode == pn::kShieldsModeStandard) {
    return 1;
  }
  if (*mode == pn::kShieldsModeStrict) {
    return 2;
  }
  return -1;
}

bool IsHexColor(std::string_view text) {
  return text.size() == 7 && text[0] == '#' &&
         std::all_of(text.begin() + 1, text.end(), base::IsHexDigit<char>);
}

std::u16string CapProfileName(std::u16string name) {
  if (name.size() > kMaxProfileNameChars) {
    name.resize(kMaxProfileNameChars);
    // Why: a cut between a surrogate pair leaves a broken character.
    if (!name.empty() && name.back() >= 0xD800 && name.back() <= 0xDBFF) {
      name.pop_back();
    }
  }
  return name;
}

std::optional<base::Value> CleanLocalStatePref(std::string_view name,
                                               const base::Value& value) {
  if (name == pn::kProfiles) {
    return CleanProfileMetaDict(value);
  }
  if (name == pn::kLinkRules) {
    return CleanLinkRules(value);
  }
  if (name == pn::kThemeMode) {
    return IfOneOf(value, {pn::kThemeModeLight, pn::kThemeModeDark,
                           pn::kThemeModeSystem});
  }
  if (name == pn::kThemeDensity) {
    return IfOneOf(value,
                   {pn::kThemeDensityCompact, pn::kThemeDensityComfortable});
  }
  if (name == pn::kThemeRadius) {
    return IfOneOf(value, {pn::kThemeRadiusSharp, pn::kThemeRadiusNormal,
                           pn::kThemeRadiusRound});
  }
  if (name == pn::kThemeFontScale) {
    return IntIn(value, pn::kThemeFontScaleMin, pn::kThemeFontScaleMax);
  }
  // Why these bounds: wide enough for any real setting, narrow enough that a
  // crafted file can't set a 0 MB budget or a cache of terabytes.
  if (name == pn::kMemoryBudgetMb) {
    return IntIn(value, 256, 262144);
  }
  if (name == pn::kMemoryIdleSleepMin || name == pn::kMemoryBatterySleepMin) {
    return IntIn(value, 1, 1440);
  }
  if (name == pn::kMemoryHoverWakeMs) {
    return IntIn(value, 0, 5000);
  }
  if (name == pn::kMemoryProfileCacheMb) {
    return IntIn(value, 1, 4096);
  }
  if (name == pn::kMemoryTotalCacheMb) {
    return IntIn(value, 1, 65536);
  }
  if (name == pn::kMemoryBudgetEnabled || name == pn::kMemoryNeverSleepPinned) {
    return Bool(value);
  }
  if (name == pn::kFilterUpdateHours) {
    return IntIn(value, pn::kFilterUpdateHoursMin, pn::kFilterUpdateHoursMax);
  }
  if (name == pn::kUpdateChannel) {
    return IfOneOf(value, {pn::kUpdateChannelStable, pn::kUpdateChannelBeta});
  }
  return std::nullopt;
}

std::optional<base::Value> CleanProfilePref(std::string_view name,
                                            const base::Value& value) {
  if (name == pn::kShieldsEnabled || name == pn::kShieldsCleanLinks) {
    return Bool(value);
  }
  if (name == pn::kShieldsSites) {
    return CleanShieldsSites(value);
  }
  if (name == pn::kThemeAccent) {
    return value.is_string() && IsHexColor(value.GetString())
               ? std::optional<base::Value>(value.Clone())
               : std::nullopt;
  }
  if (name == pn::kToolbarButtons) {
    return CleanToolbarButtons(value);
  }
  if (name == pn::kSyncEnabledTypes) {
    return CleanSyncTypes(value);
  }
  return std::nullopt;
}

base::DictValue MergeProfileMeta(const base::DictValue& local,
                                 const base::DictValue& restored) {
  base::DictValue merged = local.Clone();
  for (const auto [id, meta_value] : restored) {
    const base::DictValue* meta = meta_value.GetIfDict();
    if (!meta) {
      continue;
    }
    base::DictValue* entry = merged.EnsureDict(id);
    const bool was_locked = entry->FindBool(kMetaLockWithHello).value_or(false);
    for (const auto [key, value] : *meta) {
      entry->Set(key, value.Clone());
    }
    if (was_locked) {
      entry->Set(kMetaLockWithHello, true);
    }
  }
  return merged;
}

base::ListValue MergeLinkRules(const base::ListValue& local,
                               const base::ListValue& restored) {
  base::ListValue merged = local.Clone();
  for (const base::Value& rule : restored) {
    const base::DictValue* dict = rule.GetIfDict();
    const std::string* id = dict ? dict->FindString(kRuleId) : nullptr;
    if (!id) {
      continue;
    }
    auto same = std::ranges::find_if(merged, [&](const base::Value& mine) {
      const base::DictValue* d = mine.GetIfDict();
      const std::string* my_id = d ? d->FindString(kRuleId) : nullptr;
      return my_id && *my_id == *id;
    });
    if (same != merged.end()) {
      *same = rule.Clone();
    } else if (merged.size() < kMaxLinkRules) {
      merged.Append(rule.Clone());
    }
  }
  return merged;
}

base::DictValue MergeShieldsSites(const base::DictValue& local,
                                  const base::DictValue& restored) {
  base::DictValue merged = local.Clone();
  for (const auto [origin, setting] : restored) {
    const int restored_rank = ShieldsRank(setting);
    if (restored_rank < 0) {
      continue;
    }
    const base::Value* mine = merged.Find(origin);
    if (!mine) {
      // Why: an "off" entry for a site this PC has no rule for would lower
      // protection; room is capped like the shields page.
      if (restored_rank == 0 || merged.size() >= kMaxShieldsSites) {
        continue;
      }
    } else if (restored_rank <= ShieldsRank(*mine)) {
      continue;
    }
    merged.Set(origin, setting.Clone());
  }
  return merged;
}

}  // namespace eg::backup
