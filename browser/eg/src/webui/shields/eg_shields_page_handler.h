// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-shields (P3-17): eg.mojom.ShieldsPageHandler.
// Reads and writes eg.shields.* (profile) and reads eg.filters.* (Local
// State). One GetPageData() on load (rule W2); a change to any of those
// prefs, from any window, is pushed to the page.

#ifndef CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class PrefService;
class Profile;

namespace eg {

class EgShieldsStats;

class EgShieldsPageHandler : public mojom::ShieldsPageHandler {
 public:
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

  // mojom::ShieldsPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void SetSiteMode(const std::string& origin,
                   mojom::ShieldsMode mode,
                   SetSiteModeCallback callback) override;
  void SetShieldsEnabled(bool enabled) override;

 private:
  mojom::ShieldsPageDataPtr BuildPageData() const;
  void OnPrefsChanged();

  mojo::Receiver<mojom::ShieldsPageHandler> receiver_;
  mojo::Remote<mojom::ShieldsPage> page_;
  const raw_ptr<Profile> profile_;
  const raw_ptr<PrefService> prefs_;
  const raw_ptr<PrefService> local_state_;
  std::unique_ptr<EgShieldsStats> stats_;
  PrefChangeRegistrar profile_registrar_;
  PrefChangeRegistrar local_state_registrar_;
};

}  // namespace eg

#endif  // CHROME_BROWSER_EG_WEBUI_SHIELDS_EG_SHIELDS_PAGE_HANDLER_H_
