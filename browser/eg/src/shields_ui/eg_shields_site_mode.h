// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) per-site Shields mode (ShieldsSiteSetting, architecture 4.1):
// reads and writes profile pref eg.shields.sites, a dict keyed by the
// serialized origin with {mode, updated_at}. A missing origin means
// standard. The address bar Shields row (P5-01) uses it; the network
// blocker (P3-07) reads the same pref.

#ifndef CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_SITE_MODE_H_
#define CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_SITE_MODE_H_

#include <optional>
#include <string>
#include <string_view>

class GURL;
class PrefService;

namespace eg::shields_ui {

enum class ShieldsMode { kStandard, kStrict, kOff };

// Keys inside one ShieldsSiteSetting dict.
inline constexpr char kSiteModeKey[] = "mode";
inline constexpr char kSiteUpdatedAtKey[] = "updated_at";

// Only http(s) pages get a per-site mode; chrome:// and file pages have no
// ads to block and no stable origin to key on.
bool CanSetShieldsForUrl(const GURL& url);

// The eg.shields.sites key for `url`: its serialized origin, such as
// "https://shop.test". Empty when CanSetShieldsForUrl() is false.
std::string SiteKey(const GURL& url);

std::string_view ModeToString(ShieldsMode mode);
std::optional<ShieldsMode> ModeFromString(std::string_view value);

// The master switch eg.shields.enabled for this profile.
bool IsShieldsEnabled(const PrefService& prefs);

// The mode saved for `url`'s origin; standard when nothing (or an unknown
// value) is saved.
ShieldsMode GetSiteMode(const PrefService& prefs, const GURL& url);

// Saves `mode` for `url`'s origin. Standard removes the entry, so the dict
// only holds sites the user changed. No-op for URLs CanSetShieldsForUrl()
// rejects.
void SetSiteMode(PrefService& prefs, const GURL& url, ShieldsMode mode);

}  // namespace eg::shields_ui

#endif  // CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_SITE_MODE_H_
