// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields_ui/eg_shields_site_mode.h"

#include <string>
#include <utility>

#include "base/json/values_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::shields_ui {

namespace pn = eg::pref_names;

bool CanSetShieldsForUrl(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

std::string SiteKey(const GURL& url) {
  if (!CanSetShieldsForUrl(url)) {
    return std::string();
  }
  return url::Origin::Create(url).Serialize();
}

std::string_view ModeToString(ShieldsMode mode) {
  switch (mode) {
    case ShieldsMode::kStandard:
      return pn::kShieldsModeStandard;
    case ShieldsMode::kStrict:
      return pn::kShieldsModeStrict;
    case ShieldsMode::kOff:
      return pn::kShieldsModeOff;
  }
  return pn::kShieldsModeStandard;
}

std::optional<ShieldsMode> ModeFromString(std::string_view value) {
  if (value == pn::kShieldsModeStandard) {
    return ShieldsMode::kStandard;
  }
  if (value == pn::kShieldsModeStrict) {
    return ShieldsMode::kStrict;
  }
  if (value == pn::kShieldsModeOff) {
    return ShieldsMode::kOff;
  }
  return std::nullopt;
}

bool IsShieldsEnabled(const PrefService& prefs) {
  return prefs.GetBoolean(pn::kShieldsEnabled);
}

ShieldsMode GetSiteMode(const PrefService& prefs, const GURL& url) {
  const std::string key = SiteKey(url);
  if (key.empty()) {
    return ShieldsMode::kStandard;
  }
  // Why FindDict, not a dotted path: origin keys contain dots and colons.
  const base::DictValue* site = prefs.GetDict(pn::kShieldsSites).FindDict(key);
  if (!site) {
    return ShieldsMode::kStandard;
  }
  const std::string* mode = site->FindString(kSiteModeKey);
  return mode ? ModeFromString(*mode).value_or(ShieldsMode::kStandard)
              : ShieldsMode::kStandard;
}

void SetSiteMode(PrefService& prefs, const GURL& url, ShieldsMode mode) {
  const std::string key = SiteKey(url);
  if (key.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(&prefs, pn::kShieldsSites);
  if (mode == ShieldsMode::kStandard) {
    update->Remove(key);
    return;
  }
  base::DictValue site;
  site.Set(kSiteModeKey, ModeToString(mode));
  site.Set(kSiteUpdatedAtKey, base::TimeToValue(base::Time::Now()));
  update->Set(key, std::move(site));
}

}  // namespace eg::shields_ui
