// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_site_mode.h"

#include <utility>

#include "base/json/values_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "url/origin.h"
#include "url/scheme_host_port.h"
#include "url/url_constants.h"

namespace eg::shields {

namespace pn = ::eg::pref_names;

namespace {

// Word the Shields UI uses for strict; accepted so a page never stores it.
constexpr char kAggressiveAlias[] = "aggressive";

// Drops the entry with the oldest (or a missing) updated_at, so the dict
// stays within kMaxShieldsSites.
void RemoveOldestSite(base::DictValue& sites) {
  std::optional<std::string> oldest_key;
  std::optional<base::Time> oldest_time;
  for (const auto [key, value] : sites) {
    std::optional<base::Time> time;
    if (const base::DictValue* entry = value.GetIfDict()) {
      if (const base::Value* updated = entry->Find(kShieldsSiteUpdatedAtKey)) {
        time = base::ValueToTime(*updated);
      }
    }
    const base::Time when = time.value_or(base::Time());
    if (!oldest_time || when < *oldest_time) {
      oldest_time = when;
      oldest_key = key;
    }
  }
  if (oldest_key) {
    sites.Remove(*oldest_key);
  }
}

}  // namespace

std::string_view ShieldsModeToString(ShieldsMode mode) {
  switch (mode) {
    case ShieldsMode::kOff:
      return pn::kShieldsModeOff;
    case ShieldsMode::kStandard:
      return pn::kShieldsModeStandard;
    case ShieldsMode::kStrict:
      return pn::kShieldsModeStrict;
  }
  return pn::kShieldsModeStandard;
}

std::optional<ShieldsMode> ShieldsModeFromString(std::string_view value) {
  if (value == pn::kShieldsModeOff) {
    return ShieldsMode::kOff;
  }
  if (value == pn::kShieldsModeStandard) {
    return ShieldsMode::kStandard;
  }
  if (value == pn::kShieldsModeStrict || value == kAggressiveAlias) {
    return ShieldsMode::kStrict;
  }
  return std::nullopt;
}

std::string ShieldsSiteKey(const url::Origin& site) {
  // Why the precursor: a sandboxed frame's opaque origin still belongs to
  // the site that made it, and its requests follow that site's choice.
  const url::SchemeHostPort& tuple = site.GetTupleOrPrecursorTupleIfOpaque();
  if (!tuple.IsValid() || (tuple.scheme() != url::kHttpsScheme &&
                           tuple.scheme() != url::kHttpScheme)) {
    return std::string();
  }
  return tuple.Serialize();
}

ShieldsMode GetSiteShieldsMode(const PrefService& prefs,
                               const url::Origin& site) {
  const std::string key = ShieldsSiteKey(site);
  if (key.empty()) {
    return ShieldsMode::kStandard;
  }
  const base::DictValue* entry =
      prefs.GetDict(pn::kShieldsSites).FindDict(key);
  if (!entry) {
    return ShieldsMode::kStandard;
  }
  const std::string* mode = entry->FindString(kShieldsSiteModeKey);
  if (!mode) {
    return ShieldsMode::kStandard;
  }
  return ShieldsModeFromString(*mode).value_or(ShieldsMode::kStandard);
}

ShieldsMode GetEffectiveShieldsMode(const PrefService& prefs,
                                    const url::Origin& site) {
  if (!prefs.GetBoolean(pn::kShieldsEnabled) || ShieldsSiteKey(site).empty()) {
    return ShieldsMode::kOff;
  }
  return GetSiteShieldsMode(prefs, site);
}

bool SetSiteShieldsMode(PrefService& prefs,
                        const url::Origin& site,
                        ShieldsMode mode) {
  const std::string key = ShieldsSiteKey(site);
  if (key.empty()) {
    return false;
  }
  ScopedDictPrefUpdate update(&prefs, pn::kShieldsSites);
  if (mode == ShieldsMode::kStandard) {
    update->Remove(key);
    return true;
  }
  // Why a cap: every site choice lives in the profile's Preferences file,
  // which is read at startup; the oldest choice goes first.
  while (!update->contains(key) && update->size() >= kMaxShieldsSites) {
    RemoveOldestSite(update.Get());
  }
  base::DictValue entry;
  entry.Set(kShieldsSiteModeKey, ShieldsModeToString(mode));
  entry.Set(kShieldsSiteUpdatedAtKey, base::TimeToValue(base::Time::Now()));
  update->Set(key, std::move(entry));
  return true;
}

}  // namespace eg::shields
