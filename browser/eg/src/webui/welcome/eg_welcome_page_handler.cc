// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/welcome/eg_welcome_page_handler.h"

#include <stddef.h>

#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_service.h"

namespace eg::welcome {

namespace {

// Why a cap: the page lists every id it sends back; a compromised renderer
// must not make the browser queue an unbounded list.
constexpr size_t kMaxSourcesPerCall = 64;

}  // namespace

EgWelcomePageHandler::EgWelcomePageHandler(
    mojo::PendingReceiver<eg::mojom::WelcomePageHandler> receiver,
    mojo::PendingRemote<eg::mojom::WelcomePage> page,
    Profile* profile,
    std::unique_ptr<WelcomeImporter> importer)
    : receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      profile_(profile),
      importer_(std::move(importer)) {}

EgWelcomePageHandler::~EgWelcomePageHandler() = default;

void EgWelcomePageHandler::GetChromeProfiles(
    GetChromeProfilesCallback callback) {
  // Why a weak pointer: detection runs on other threads and the page can be
  // closed before it answers.
  importer_->GetChromeProfiles(base::BindOnce(&EgWelcomePageHandler::OnSources,
                                              weak_factory_.GetWeakPtr(),
                                              std::move(callback)));
}

void EgWelcomePageHandler::ImportChromeProfiles(
    const std::vector<std::string>& source_ids) {
  if (source_ids.empty() || source_ids.size() > kMaxSourcesPerCall) {
    receiver_.ReportBadMessage("eg-welcome: bad number of import sources");
    return;
  }
  importer_->Import(source_ids,
                    base::BindRepeating(&EgWelcomePageHandler::OnProgress,
                                        weak_factory_.GetWeakPtr()),
                    base::BindRepeating(&EgWelcomePageHandler::OnFinished,
                                        weak_factory_.GetWeakPtr()));
}

void EgWelcomePageHandler::FinishWelcome() {
  // Why Helium's pref: its startup check (onboarding-page.patch, pointed at
  // chrome://eg-welcome by webui/eg-welcome-page.patch) opens this page until
  // the pref is true.
  profile_->GetPrefs()->SetBoolean(prefs::kHeliumDidOnboarding, true);
}

void EgWelcomePageHandler::OnSources(GetChromeProfilesCallback callback,
                                     std::vector<ChromeSource> sources) {
  std::vector<eg::mojom::ChromeProfileSourcePtr> out;
  out.reserve(sources.size());
  for (ChromeSource& source : sources) {
    out.push_back(eg::mojom::ChromeProfileSource::New(
        std::move(source.source_id), std::move(source.name)));
  }
  std::move(callback).Run(std::move(out));
}

void EgWelcomePageHandler::OnProgress(const std::string& source_id,
                                      uint8_t percent) {
  page_->OnImportProgress(source_id, percent);
}

void EgWelcomePageHandler::OnFinished(const std::string& source_id,
                                      bool success) {
  page_->OnImportFinished(source_id, success);
}

}  // namespace eg::welcome
