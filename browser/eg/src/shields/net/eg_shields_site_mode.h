// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Per-site Shields mode (P3-07). The profile pref eg.shields.sites holds one
// ShieldsSiteSetting dict per site, keyed by the top-level origin
// ("https://news.site.in"): {mode, updated_at}. A site with no entry is
// standard; eg.shields.enabled = false turns Shields off for every site of
// the profile. The request proxy (P3-06), the cosmetic filters (P3-08), the
// Shields button (P5-01) and chrome://eg-shields all read and write the
// setting through these functions only, so the key and value format stay in
// one place.

#ifndef CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_SITE_MODE_H_
#define CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_SITE_MODE_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

class PrefService;

namespace url {
class Origin;
}  // namespace url

namespace eg::shields {

enum class ShieldsMode {
  // Nothing is blocked, no CSP is added, no cosmetic filter runs.
  kOff,
  // Third-party requests are checked; first-party ones only by $important
  // rules, so a site's own scripts and pages keep working.
  kStandard,
  // First- and third-party requests are checked, main frames included.
  kStrict,
};

// ShieldsSiteSetting dict keys (architecture section 4).
inline constexpr char kShieldsSiteModeKey[] = "mode";
inline constexpr char kShieldsSiteUpdatedAtKey[] = "updated_at";
// Most sites eg.shields.sites keeps; adding one more drops the oldest.
inline constexpr size_t kMaxShieldsSites = 5000;

// "off", "standard" or "strict" (the stored values, eg_prefs.h).
std::string_view ShieldsModeToString(ShieldsMode mode);
// Parses a stored or page-sent value. "aggressive" is read as strict (the
// word the Shields UI shows); anything else unknown gives nullopt.
std::optional<ShieldsMode> ShieldsModeFromString(std::string_view value);

// The eg.shields.sites key for `site`: its serialized origin. Opaque
// origins use their precursor; a site that is not http(s) gives "" (Shields
// never acts there and nothing is stored for it).
std::string ShieldsSiteKey(const url::Origin& site);

// The site's own choice, ignoring the master switch: what the Shields button
// shows. Standard when the site has no entry or a bad one.
ShieldsMode GetSiteShieldsMode(const PrefService& prefs,
                               const url::Origin& site);

// The mode that applies to requests whose top-level site is `site`: off when
// eg.shields.enabled is false or the site is not http(s), else the site's.
ShieldsMode GetEffectiveShieldsMode(const PrefService& prefs,
                                    const url::Origin& site);

// Stores the site's choice with updated_at = now. Standard (the default)
// removes the entry so the dict holds only real choices; past
// kMaxShieldsSites entries the oldest is dropped. Returns false and
// stores nothing for a site that is not http(s).
bool SetSiteShieldsMode(PrefService& prefs,
                        const url::Origin& site,
                        ShieldsMode mode);

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_NET_EG_SHIELDS_SITE_MODE_H_
