// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-shields (P3-17, B6 R6/R7):
// eg.mojom.ShieldsPageHandler. Reads and writes eg.shields.* (profile) and
// eg.filters.lists (Local State), and the Chromium defaults the page shows:
// HTTPS-Only Mode, third-party cookie blocking and the default JavaScript
// setting. One GetPageData() on load (rule W2); a change to any of those,
// from any window, is pushed to the page.

#ifndef CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class PrefService;
class Profile;

namespace eg {

class EgShieldsStats;

class EgShieldsPageHandler : public mojom::ShieldsPageHandler,
                             public content_settings::Observer {
 public:
  // Days in ShieldsPageData.last_7_days.
  static constexpr size_t kDaysShown = 7;
  // Longest filter list id SetFilterListEnabled accepts.
  static constexpr size_t kMaxFilterListIdLength = 64;

  // `local_state` may be null (tests); the filter list part is then empty.
  EgShieldsPageHandler(
      mojo::PendingReceiver<mojom::ShieldsPageHandler> receiver,
      mojo::PendingRemote<mojom::ShieldsPage> page,
      Profile* profile,
      PrefService* local_state,
      std::unique_ptr<EgShieldsStats> stats);
  EgShieldsPageHandler(const EgShieldsPageHandler&) = delete;
  EgShieldsPageHandler& operator=(const EgShieldsPageHandler&) = delete;
  ~EgShieldsPageHandler() override;

  // The serialized origin of `input` when it is an http or https URL or
  // origin of at most 2048 characters with a host of at most 253; nullopt
  // for anything else. Public for tests.
  static std::optional<std::string> NormalizeOrigin(std::string_view input);

  // Fills `data.last_7_days` (exactly kDaysShown entries, oldest first,
  // today last; missing days are 0) and `data.week_total` from `stats`.
  // All 0 while the counts are not available. `profile` is passed through
  // to `stats` only. Public for tests.
  static void FillWeek(const EgShieldsStats& stats,
                       const Profile* profile,
                       mojom::ShieldsPageData& data);

  // Sets "enabled" of the eg.filters.lists entry whose id is `id`. False,
  // and `lists` unchanged, when `id` is empty, longer than
  // kMaxFilterListIdLength or not in `lists`. Public for tests.
  static bool SetFilterListEnabledInList(base::ListValue& lists,
                                         std::string_view id,
                                         bool enabled);

  // mojom::ShieldsPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void SetSiteMode(const std::string& origin,
                   mojom::ShieldsMode mode,
                   SetSiteModeCallback callback) override;
  void SetShieldsEnabled(bool enabled) override;
  void SetHttpsOnly(bool on, SetHttpsOnlyCallback callback) override;
  void SetBlockThirdPartyCookies(
      bool on,
      SetBlockThirdPartyCookiesCallback callback) override;
  void SetBlockScripts(bool on, SetBlockScriptsCallback callback) override;
  void SetFilterListEnabled(const std::string& id,
                            bool enabled,
                            SetFilterListEnabledCallback callback) override;

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

 private:
  mojom::ShieldsPageDataPtr BuildPageData() const;
  // False when `pref` (a profile pref) is set by policy or this is an
  // incognito profile: the page then leaves it alone.
  bool CanChangeProfilePref(std::string_view pref) const;
  void OnPrefsChanged();

  mojo::Receiver<mojom::ShieldsPageHandler> receiver_;
  mojo::Remote<mojom::ShieldsPage> page_;
  const raw_ptr<Profile> profile_;
  const raw_ptr<PrefService> prefs_;
  const raw_ptr<PrefService> local_state_;
  const raw_ptr<HostContentSettingsMap> content_settings_;
  std::unique_ptr<EgShieldsStats> stats_;
  PrefChangeRegistrar profile_registrar_;
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      content_settings_observation_{this};
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_
