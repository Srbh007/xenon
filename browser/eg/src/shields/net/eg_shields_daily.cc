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

#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/numerics/clamped_math.h"
#include "base/strings/stringprintf.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "chrome/browser/profiles/profile_selections.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_context.h"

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

// Blocked counts of one profile not yet written to the pref (the same
// date → count dict), written at most once a minute and at shutdown.
class DailyService : public KeyedService {
 public:
  explicit DailyService(PrefService* prefs) : prefs_(prefs) {}
  DailyService(const DailyService&) = delete;
  DailyService& operator=(const DailyService&) = delete;
  ~DailyService() override = default;

  void Add() {
    if (!prefs_) {
      return;
    }
    AddBlocked(pending_, DateKey(base::Time::Now()), 1u);
    // Why only when idle: restarting would push the write back on every
    // block, so a page blocking steadily would never be written.
    if (!flush_timer_.IsRunning()) {
      flush_timer_.Start(FROM_HERE, kFlushDelay, this, &DailyService::Flush);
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

  // KeyedService:
  void Shutdown() override {
    flush_timer_.Stop();
    Flush();
    // Why null: the prefs go with the profile; nothing is counted after
    // this (RecordBlocked also checks ShutdownStarted()).
    prefs_ = nullptr;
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

  raw_ptr<PrefService> prefs_;
  base::DictValue pending_;
  base::OneShotTimer flush_timer_;
};

// Why created on the first block and not with the profile: no Chromium file
// lists it in EnsureBrowserContextKeyedServiceFactoriesBuilt (no Chromium
// edits, B6 L14); with Chrome's loose registration
// (KEYED_SERVICE_HAS_TIGHT_REGISTRATION is false with Blink) a factory that
// is not created with its context may be built after the first profile.
// Why regular profiles only: incognito and guest browsing leaves no count
// on disk.
class DailyServiceFactory final : public ProfileKeyedServiceFactory {
 public:
  static DailyServiceFactory* GetInstance() {
    static base::NoDestructor<DailyServiceFactory> instance;
    return instance.get();
  }

  DailyService* Get(Profile* profile, bool create) {
    return static_cast<DailyService*>(
        GetServiceForBrowserContext(profile, create));
  }

 private:
  friend class base::NoDestructor<DailyServiceFactory>;

  DailyServiceFactory()
      : ProfileKeyedServiceFactory(
            "EgShieldsDailyService",
            ProfileSelections::BuildForRegularProfile()) {}
  ~DailyServiceFactory() override = default;

  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override {
    return std::make_unique<DailyService>(
        Profile::FromBrowserContext(context)->GetPrefs());
  }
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
  sum += n;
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
  // Why ShutdownStarted: a keyed service looked up for a profile whose
  // services are gone is a fatal error, and late requests can still finish
  // while the profile is being destroyed.
  if (!profile || profile->ShutdownStarted()) {
    return;
  }
  DailyService* service =
      DailyServiceFactory::GetInstance()->Get(profile, /*create=*/true);
  if (service) {
    service->Add();
  }
}

std::vector<uint32_t> GetDays(const Profile* profile, int days) {
  if (!profile) {
    return std::vector<uint32_t>(static_cast<size_t>(ClampDays(days)), 0u);
  }
  // Why a const_cast: the factory API takes a mutable context; nothing is
  // changed or created here (create=false).
  Profile* original = const_cast<Profile*>(profile->GetOriginalProfile());
  base::DictValue dict =
      original->GetPrefs()->GetDict(::eg::pref_names::kShieldsDailyBlocked)
          .Clone();
  if (!original->ShutdownStarted()) {
    if (const DailyService* service =
            DailyServiceFactory::GetInstance()->Get(original,
                                                    /*create=*/false)) {
      service->MergePendingInto(dict);
    }
  }
  return LastDays(dict, base::Time::Now(), days);
}

}  // namespace eg::shields::daily
