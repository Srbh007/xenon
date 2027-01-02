// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/net/eg_shields_daily.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/clamped_math.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::shields::daily {

namespace {

// Why a minute: often enough that a crash loses at most a minute of counts,
// rare enough that a busy page does not write the profile prefs file on
// every blocked request.
constexpr base::TimeDelta kFlushDelay = base::Minutes(1);

int ClampDays(int days) {
  return std::clamp(days, 1, kDailyDaysKept);
}

// Local noon of the day of `time`. Why noon: stepping back whole days of
// 24 h from noon stays on the right date across DST changes (a day of 23 or
// 25 hours moves noon by one hour, never across midnight).
base::Time LocalNoon(base::Time time) {
  base::Time::Exploded exploded;
  time.LocalExplode(&exploded);
  exploded.hour = 12;
  exploded.minute = 0;
  exploded.second = 0;
  exploded.millisecond = 0;
  base::Time noon;
  if (!base::Time::FromLocalExploded(exploded, &noon)) {
    return time;
  }
  return noon;
}

uint32_t CountOf(const base::DictValue& dict, const std::string& key) {
  const std::optional<int> count = dict.FindInt(key);
  return count.has_value() && *count > 0 ? static_cast<uint32_t>(*count) : 0u;
}

// Key of the pending daily counts in the profile's user data.
const char kDailyCountsKey[] = "eg_shields_daily_counts";

// Blocked counts of one regular profile not yet written to the pref (the
// same date -> count dict), written at most once a minute and when the
// profile is about to be destroyed.
// Why profile user data and not a KeyedService (gap check C7): since 159,
// chrome_browser_main.cc calls DisallowKeyedServiceFactoryRegistration()
// before the first profile, so a factory must be listed in
// EnsureBrowserContextKeyedServiceFactoriesBuilt(), a Chromium file this
// lane may not edit; a late factory sends a crash dump every session.
// Why safe at shutdown: OnProfileWillBeDestroyed runs from
// Profile::MaybeSendDestroyedNotification at the start of ~ProfileImpl,
// while the prefs and the observer list are alive; this object stops
// observing there, because it is destroyed later with the user data, after
// the profile's observer list is gone.
class DailyCounts : public base::SupportsUserData::Data,
                    public ProfileObserver {
 public:
  DailyCounts(Profile* profile, PrefService* prefs)
      : profile_(profile), prefs_(prefs) {
    profile_->AddObserver(this);
  }
  DailyCounts(const DailyCounts&) = delete;
  DailyCounts& operator=(const DailyCounts&) = delete;
  // Why no RemoveObserver here: the profile's observer list is already gone
  // (see above); OnProfileWillBeDestroyed has removed this object.
  ~DailyCounts() override { DCHECK(!profile_); }

  void Add() {
    if (!prefs_) {
      return;
    }
    AddBlocked(pending_, DateKey(base::Time::Now()), 1u);
    // Why only when idle: restarting would push the write back on every
    // block, so a page blocking steadily would never be written.
    if (!flush_timer_.IsRunning()) {
      flush_timer_.Start(FROM_HERE, kFlushDelay, this, &DailyCounts::Flush);
    }
  }

  void MergePendingInto(base::DictValue& dict) const {
    for (const auto [date, count] : pending_) {
      const std::optional<int> n = count.GetIfInt();
      if (n.has_value() && *n > 0) {
        AddBlocked(dict, date, static_cast<uint32_t>(*n));
      }
    }
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    flush_timer_.Stop();
    Flush();
    prefs_ = nullptr;
    profile_->RemoveObserver(this);
    profile_ = nullptr;
  }

 private:
  void Flush() {
    if (!prefs_ || pending_.empty()) {
      return;
    }
    ScopedDictPrefUpdate update(*prefs_,
                                ::eg::pref_names::kShieldsDailyBlocked);
    MergePendingInto(update.Get());
    Prune(update.Get(), base::Time::Now());
    pending_.clear();
  }

  raw_ptr<Profile> profile_;
  raw_ptr<PrefService> prefs_;
  base::DictValue pending_;
  base::OneShotTimer flush_timer_;
};

}  // namespace

std::string DateKey(base::Time time) {
  base::Time::Exploded exploded;
  time.LocalExplode(&exploded);
  return base::StringPrintf("%04d-%02d-%02d", exploded.year, exploded.month,
                            exploded.day_of_month);
}

std::vector<std::string> DateKeys(base::Time today, int days) {
  days = ClampDays(days);
  const base::Time noon = LocalNoon(today);
  std::vector<std::string> keys;
  keys.reserve(static_cast<size_t>(days));
  for (int back = days - 1; back >= 0; --back) {
    keys.push_back(DateKey(noon - base::Days(back)));
  }
  return keys;
}

void AddBlocked(base::DictValue& dict, const std::string& date, uint32_t n) {
  const std::optional<int> old = dict.FindInt(date);
  base::ClampedNumeric<int> sum = old.has_value() && *old > 0 ? *old : 0;
  sum += base::saturated_cast<int>(n);
  dict.Set(date, static_cast<int>(sum));
}

std::vector<uint32_t> LastDays(const base::DictValue& dict,
                               base::Time today,
                               int days) {
  std::vector<uint32_t> counts;
  for (const std::string& key : DateKeys(today, days)) {
    counts.push_back(CountOf(dict, key));
  }
  return counts;
}

std::vector<uint32_t> Last7Days(const base::DictValue& dict, base::Time today) {
  return LastDays(dict, today, 7);
}

void Prune(base::DictValue& dict, base::Time today) {
  const std::vector<std::string> kept_keys = DateKeys(today, kDailyDaysKept);
  const std::set<std::string> kept(kept_keys.begin(), kept_keys.end());
  std::vector<std::string> remove;
  for (const auto [key, value] : dict) {
    if (!kept.contains(key) || !value.is_int()) {
      remove.push_back(key);
    }
  }
  for (const std::string& key : remove) {
    dict.Remove(key);
  }
}

void RecordBlocked(Profile* profile) {
  // Why ShutdownStarted: nothing is counted once the profile is going away
  // (the pending counts were flushed then). Why regular only: incognito and
  // guest browsing leaves no count on disk.
  if (!profile || profile->ShutdownStarted() || !profile->IsRegularProfile()) {
    return;
  }
  auto* counts =
      static_cast<DailyCounts*>(profile->GetUserData(kDailyCountsKey));
  if (!counts) {
    auto owned = std::make_unique<DailyCounts>(profile, profile->GetPrefs());
    counts = owned.get();
    profile->SetUserData(kDailyCountsKey, std::move(owned));
  }
  counts->Add();
}

std::vector<uint32_t> GetDays(const Profile* profile, int days) {
  if (!profile) {
    return std::vector<uint32_t>(static_cast<size_t>(ClampDays(days)), 0u);
  }
  const Profile* original = profile->GetOriginalProfile();
  base::DictValue dict =
      original->GetPrefs()->GetDict(::eg::pref_names::kShieldsDailyBlocked)
          .Clone();
  if (const auto* counts = static_cast<const DailyCounts*>(
          original->GetUserData(kDailyCountsKey))) {
    counts->MergePendingInto(dict);
  }
  return LastDays(dict, base::Time::Now(), days);
}

}  // namespace eg::shields::daily
