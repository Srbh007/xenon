// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields handler (P3-17, B6 R6/R7). See
// eg_shields_page_handler.h.

#include "chrome/browser/eg/webui/shields/eg_shields_page_handler.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/time/time.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg {

namespace {

namespace pn = pref_names;

// ShieldsSiteSetting dict keys (architecture section 4.1).
constexpr char kSiteMode[] = "mode";
constexpr char kSiteUpdatedAt[] = "updated_at";

// Why a cap: the dict lives in the profile prefs file, which is read on
// every start; a runaway script on this page must not bloat it.
constexpr size_t kMaxSites = 5000;

constexpr size_t kMaxOriginInputLength = 2048;
constexpr size_t kMaxHostLength = 253;

std::optional<mojom::ShieldsMode> ModeFromPref(std::string_view value) {
  if (value == pn::kShieldsModeStandard) {
    return mojom::ShieldsMode::kStandard;
  }
  if (value == pn::kShieldsModeStrict) {
    return mojom::ShieldsMode::kStrict;
  }
  if (value == pn::kShieldsModeOff) {
    return mojom::ShieldsMode::kOff;
  }
  return std::nullopt;
}

const char* ModeToPref(mojom::ShieldsMode mode) {
  switch (mode) {
    case mojom::ShieldsMode::kStrict:
      return pn::kShieldsModeStrict;
    case mojom::ShieldsMode::kOff:
      return pn::kShieldsModeOff;
    case mojom::ShieldsMode::kStandard:
      return pn::kShieldsModeStandard;
  }
  return pn::kShieldsModeStandard;
}

double ToJsMs(std::optional<base::Time> time) {
  if (!time || time->is_null()) {
    return 0;
  }
  return time->InMillisecondsFSinceUnixEpochIgnoringNull();
}

int CookieModeValue(content_settings::CookieControlsMode mode) {
  return static_cast<int>(mode);
}

}  // namespace

EgShieldsPageHandler::EgShieldsPageHandler(
    mojo::PendingReceiver<mojom::ShieldsPageHandler> receiver,
    mojo::PendingRemote<mojom::ShieldsPage> page,
    Profile* profile,
    PrefService* local_state,
    std::unique_ptr<EgShieldsStats> stats)
    : receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      profile_(profile),
      prefs_(profile->GetPrefs()),
      local_state_(local_state),
      content_settings_(HostContentSettingsMapFactory::GetForProfile(profile)),
      stats_(std::move(stats)) {
  // Why base::Unretained: the registrars are members, so they stop
  // calling back before this object is gone.
  const auto changed = base::BindRepeating(
      &EgShieldsPageHandler::OnPrefsChanged, base::Unretained(this));
  profile_registrar_.Init(prefs_);
  profile_registrar_.Add(pn::kShieldsEnabled, changed);
  profile_registrar_.Add(pn::kShieldsSites, changed);
  profile_registrar_.Add(::prefs::kHttpsOnlyModeEnabled, changed);
  profile_registrar_.Add(::prefs::kCookieControlsMode, changed);
  if (local_state_) {
    local_state_registrar_.Init(local_state_);
    local_state_registrar_.Add(pn::kFilterLists, changed);
    local_state_registrar_.Add(pn::kFilterUpdateHours, changed);
  }
  if (content_settings_) {
    content_settings_observation_.Observe(content_settings_.get());
  }
}

EgShieldsPageHandler::~EgShieldsPageHandler() = default;

// static
std::optional<std::string> EgShieldsPageHandler::NormalizeOrigin(
    std::string_view input) {
  // Why the caps: the key is stored in the profile prefs; a DNS name is at
  // most 253 characters, and nothing a person types is longer than 2 KB.
  if (input.size() > kMaxOriginInputLength) {
    return std::nullopt;
  }
  const GURL url(input);
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty() ||
      url.host().size() > kMaxHostLength) {
    return std::nullopt;
  }
  const url::Origin origin = url::Origin::Create(url);
  if (origin.opaque()) {
    return std::nullopt;
  }
  return origin.Serialize();
}

// static
void EgShieldsPageHandler::FillWeek(const EgShieldsStats& stats,
                                    const Profile* profile,
                                    mojom::ShieldsPageData& data) {
  data.last_7_days.assign(kDaysShown, 0);
  data.week_total = 0;
  if (!stats.IsAvailable()) {
    return;
  }
  const std::vector<uint32_t> days =
      stats.GetDailyBlocked(profile, static_cast<int>(kDaysShown));
  // Why from the end: today is last; a shorter list means the older days
  // have no record (0), a longer one is cut to the newest kDaysShown.
  const size_t count = std::min(days.size(), kDaysShown);
  for (size_t i = 0; i < count; ++i) {
    data.last_7_days[kDaysShown - count + i] = days[days.size() - count + i];
  }
  data.week_total = stats.GetWeekBlocked(profile);
}

// static
bool EgShieldsPageHandler::SetFilterListEnabledInList(base::ListValue& lists,
                                                      std::string_view id,
                                                      bool enabled) {
  if (id.empty() || id.size() > kMaxFilterListIdLength) {
    return false;
  }
  for (base::Value& value : lists) {
    base::DictValue* dict = value.GetIfDict();
    const std::string* entry_id =
        dict ? dict->FindString(pn::kFilterListId) : nullptr;
    if (entry_id && *entry_id == id) {
      dict->Set(pn::kFilterListEnabled, enabled);
      return true;
    }
  }
  return false;
}

void EgShieldsPageHandler::GetPageData(GetPageDataCallback callback) {
  std::move(callback).Run(BuildPageData());
}

void EgShieldsPageHandler::SetSiteMode(const std::string& origin,
                                       mojom::ShieldsMode mode,
                                       SetSiteModeCallback callback) {
  const std::optional<std::string> key = NormalizeOrigin(origin);
  if (!key) {
    std::move(callback).Run(false);
    return;
  }
  ScopedDictPrefUpdate update(prefs_, pn::kShieldsSites);
  if (mode == mojom::ShieldsMode::kStandard) {
    // Why remove: a missing origin means standard (eg_prefs.h), so the
    // dict only holds sites the owner changed.
    update->Remove(*key);
  } else {
    if (!update->Find(*key) && update->size() >= kMaxSites) {
      std::move(callback).Run(false);
      return;
    }
    base::DictValue site;
    site.Set(kSiteMode, ModeToPref(mode));
    site.Set(kSiteUpdatedAt, base::TimeToValue(base::Time::Now()));
    update->Set(*key, std::move(site));
  }
  std::move(callback).Run(true);
}

void EgShieldsPageHandler::SetShieldsEnabled(bool enabled) {
  prefs_->SetBoolean(pn::kShieldsEnabled, enabled);
}

void EgShieldsPageHandler::SetHttpsOnly(bool on,
                                        SetHttpsOnlyCallback callback) {
  if (!CanChangeProfilePref(::prefs::kHttpsOnlyModeEnabled)) {
    std::move(callback).Run(false);
    return;
  }
  // Why only this pref: it is Chromium's strict HTTPS-First switch
  // (chrome/common/pref_names.h); the balanced-mode pref is left alone.
  prefs_->SetBoolean(::prefs::kHttpsOnlyModeEnabled, on);
  std::move(callback).Run(true);
}

void EgShieldsPageHandler::SetBlockThirdPartyCookies(
    bool on,
    SetBlockThirdPartyCookiesCallback callback) {
  if (!CanChangeProfilePref(::prefs::kCookieControlsMode)) {
    std::move(callback).Run(false);
    return;
  }
  // Why kIncognitoOnly for off: kOff acts the same since 2025
  // (cookie_settings.h); either way incognito keeps blocking them.
  const content_settings::CookieControlsMode mode =
      on ? content_settings::CookieControlsMode::kBlockThirdParty
         : content_settings::CookieControlsMode::kIncognitoOnly;
  prefs_->SetInteger(::prefs::kCookieControlsMode, CookieModeValue(mode));
  std::move(callback).Run(true);
}

void EgShieldsPageHandler::SetBlockScripts(bool on,
                                           SetBlockScriptsCallback callback) {
  // Why the checks: SetDefaultContentSetting must not run on an incognito
  // map, and a policy default wins over anything written here.
  if (!content_settings_ || profile_->IsOffTheRecord()) {
    std::move(callback).Run(false);
    return;
  }
  content_settings::ProviderType provider =
      content_settings::ProviderType::kNone;
  content_settings_->GetDefaultContentSetting(ContentSettingsType::JAVASCRIPT,
                                              &provider);
  const content_settings::SettingSource source =
      content_settings::GetSettingSourceFromProviderType(provider);
  if (source == content_settings::SettingSource::kPolicy ||
      source == content_settings::SettingSource::kSupervised ||
      source == content_settings::SettingSource::kExtension) {
    std::move(callback).Run(false);
    return;
  }
  content_settings_->SetDefaultContentSetting(
      ContentSettingsType::JAVASCRIPT,
      on ? CONTENT_SETTING_BLOCK : CONTENT_SETTING_ALLOW);
  std::move(callback).Run(true);
}

void EgShieldsPageHandler::SetFilterListEnabled(
    const std::string& id,
    bool enabled,
    SetFilterListEnabledCallback callback) {
  if (!local_state_ || local_state_->IsManagedPreference(pn::kFilterLists)) {
    std::move(callback).Run(false);
    return;
  }
  // Why a copy: nothing is written (and the engine is not reloaded) when
  // the id is unknown.
  base::ListValue lists = local_state_->GetList(pn::kFilterLists).Clone();
  if (!SetFilterListEnabledInList(lists, id, enabled)) {
    std::move(callback).Run(false);
    return;
  }
  // The adblock service watches this pref and reloads its engine.
  local_state_->SetList(pn::kFilterLists, std::move(lists));
  std::move(callback).Run(true);
}

void EgShieldsPageHandler::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  // Why only JavaScript: it is the one content setting the page shows;
  // every other change (there are many) is ignored.
  if (content_type_set.Contains(ContentSettingsType::JAVASCRIPT)) {
    OnPrefsChanged();
  }
}

bool EgShieldsPageHandler::CanChangeProfilePref(std::string_view pref) const {
  return !profile_->IsOffTheRecord() &&
         prefs_->IsUserModifiablePreference(pref);
}

mojom::ShieldsPageDataPtr EgShieldsPageHandler::BuildPageData() const {
  auto data = mojom::ShieldsPageData::New();
  data->enabled = prefs_->GetBoolean(pn::kShieldsEnabled);
  data->counts_available = stats_->IsAvailable();
  data->blocked_total = stats_->GetBlockedTotal(profile_);
  FillWeek(*stats_, profile_, *data);

  data->https_only = prefs_->GetBoolean(::prefs::kHttpsOnlyModeEnabled);
  data->block_third_party_cookies =
      prefs_->GetInteger(::prefs::kCookieControlsMode) ==
      CookieModeValue(content_settings::CookieControlsMode::kBlockThirdParty);
  data->block_scripts =
      content_settings_ &&
      content_settings_->GetDefaultContentSetting(
          ContentSettingsType::JAVASCRIPT) == CONTENT_SETTING_BLOCK;

  for (const auto [origin, value] : prefs_->GetDict(pn::kShieldsSites)) {
    const base::DictValue* dict = value.GetIfDict();
    const std::string* mode_name =
        dict ? dict->FindString(kSiteMode) : nullptr;
    const std::optional<mojom::ShieldsMode> mode =
        mode_name ? ModeFromPref(*mode_name) : std::nullopt;
    if (!mode) {
      continue;  // Why: a malformed entry is skipped, as the blocker does.
    }
    auto site = mojom::ShieldsSite::New();
    site->origin = origin;
    site->mode = *mode;
    site->blocked_count = stats_->GetBlockedCount(profile_, origin);
    site->updated_at_ms =
        ToJsMs(base::ValueToTime(dict->Find(kSiteUpdatedAt)));
    data->sites.push_back(std::move(site));
  }
  std::ranges::sort(data->sites, [](const mojom::ShieldsSitePtr& a,
                                    const mojom::ShieldsSitePtr& b) {
    return a->updated_at_ms > b->updated_at_ms;
  });

  if (local_state_) {
    data->update_hours = static_cast<uint32_t>(
        std::max(0, local_state_->GetInteger(pn::kFilterUpdateHours)));
    for (const base::Value& value : local_state_->GetList(pn::kFilterLists)) {
      const base::DictValue* dict = value.GetIfDict();
      const std::string* id =
          dict ? dict->FindString(pn::kFilterListId) : nullptr;
      if (!id) {
        continue;
      }
      auto list = mojom::FilterListInfo::New();
      list->id = *id;
      list->enabled = dict->FindBool(pn::kFilterListEnabled).value_or(true);
      list->size_kb = static_cast<uint32_t>(
          std::max(0, dict->FindInt(pn::kFilterListSizeKb).value_or(0)));
      list->last_updated_ms =
          ToJsMs(base::ValueToTime(dict->Find(pn::kFilterListLastUpdated)));
      data->filter_lists.push_back(std::move(list));
    }
  }
  return data;
}

void EgShieldsPageHandler::OnPrefsChanged() {
  if (page_.is_bound()) {
    page_->OnPageDataChanged(BuildPageData());
  }
}

}  // namespace eg
