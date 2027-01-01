// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields handler (P3-17). See eg_shields_page_handler.h.

#include "chrome/browser/eg/webui/shields/eg_shields_page_handler.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/shields/eg_shields_stats.h"
#include "chrome/browser/profiles/profile.h"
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
      stats_(std::move(stats)) {
  // Why base::Unretained: the registrars are members, so they stop
  // calling back before this object is gone.
  const auto changed = base::BindRepeating(
      &EgShieldsPageHandler::OnPrefsChanged, base::Unretained(this));
  profile_registrar_.Init(prefs_);
  profile_registrar_.Add(pn::kShieldsEnabled, changed);
  profile_registrar_.Add(pn::kShieldsSites, changed);
  if (local_state_) {
    local_state_registrar_.Init(local_state_);
    local_state_registrar_.Add(pn::kFilterLists, changed);
    local_state_registrar_.Add(pn::kFilterUpdateHours, changed);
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

mojom::ShieldsPageDataPtr EgShieldsPageHandler::BuildPageData() const {
  auto data = mojom::ShieldsPageData::New();
  data->enabled = prefs_->GetBoolean(pn::kShieldsEnabled);
  data->counts_available = stats_->IsAvailable();
  data->blocked_total = stats_->GetBlockedTotal(profile_);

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
