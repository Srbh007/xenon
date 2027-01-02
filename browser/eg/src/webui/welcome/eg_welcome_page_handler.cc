// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/welcome/eg_welcome_page_handler.h"

#include <stddef.h>

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/shell_dialogs/select_file_policy.h"
#include "ui/shell_dialogs/selected_file_info.h"

namespace eg::welcome {

namespace {

// Why a cap: the page sends back ids it was given; a compromised renderer
// must not make the browser queue an unbounded list.
constexpr size_t kMaxSourcesPerCall = 64;

// Marks onboarding done in `profile` and, when given, stores the online
// services choice.
void SetWelcomePrefs(std::optional<bool> use_online_services,
                     Profile* profile) {
  if (!profile) {
    return;
  }
  PrefService* pref_service = profile->GetPrefs();
  pref_service->SetBoolean(prefs::kHeliumDidOnboarding, true);
  if (use_online_services.has_value()) {
    pref_service->SetBoolean(prefs::kHeliumServicesConsented,
                             *use_online_services);
  }
}

// SetWelcomePrefs() for a profile the import created. Why load by path: the
// new profile may not be loaded yet; without its pref it would open
// chrome://eg-welcome again on its first window.
void SetWelcomePrefsAtPath(const base::FilePath& path,
                           std::optional<bool> use_online_services) {
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!manager || path.empty()) {
    return;
  }
  manager->LoadProfileByPath(
      path, /*incognito=*/false,
      base::BindOnce(&SetWelcomePrefs, use_online_services));
}

}  // namespace

EgWelcomePageHandler::EgWelcomePageHandler(
    mojo::PendingReceiver<eg::mojom::WelcomePageHandler> receiver,
    mojo::PendingRemote<eg::mojom::WelcomePage> page,
    Profile* profile,
    content::WebContents* web_contents,
    std::unique_ptr<WelcomeImporter> importer)
    : receiver_(this, std::move(receiver)),
      page_(std::move(page)),
      profile_(profile),
      web_contents_(web_contents),
      importer_(std::move(importer)) {}

EgWelcomePageHandler::~EgWelcomePageHandler() {
  // Why: an open picker must not call back into a destroyed listener.
  if (dialog_) {
    dialog_->ListenerDestroyed();
  }
}

void EgWelcomePageHandler::GetChromeProfiles(
    GetChromeProfilesCallback callback) {
  // Why a weak pointer: the disk is read on the thread pool and the page can
  // be closed before it answers.
  importer_->GetChromeProfiles(base::BindOnce(&EgWelcomePageHandler::OnSources,
                                              weak_factory_.GetWeakPtr(),
                                              std::move(callback)));
}

void EgWelcomePageHandler::ChoosePasswordsCsv(
    const std::string& source_id,
    ChoosePasswordsCsvCallback callback) {
  if (!known_ids_.contains(source_id)) {
    receiver_.ReportBadMessage("eg-welcome: unknown source for passwords CSV");
    return;
  }
  // Why: one native picker per window at a time.
  if (dialog_) {
    std::move(callback).Run(CsvName(source_id));
    return;
  }
  dialog_source_id_ = source_id;
  dialog_callback_ = std::move(callback);
  // Why no policy: the page itself asks for the file; Chrome's policy class
  // lives in //chrome/browser/ui, which depends on this page.
  dialog_ = ui::SelectFileDialog::Create(this, /*policy=*/nullptr);
  ui::SelectFileDialog::FileTypeInfo file_types;
  file_types.extensions = {{FILE_PATH_LITERAL("csv")}};
  dialog_->SelectFile(ui::SelectFileDialog::SELECT_OPEN_FILE,
                      /*title=*/std::u16string(),
                      /*default_path=*/base::FilePath(), &file_types,
                      /*file_type_index=*/1,
                      /*default_extension=*/FILE_PATH_LITERAL("csv"),
                      web_contents_->GetTopLevelNativeWindow());
}

void EgWelcomePageHandler::ImportChromeProfiles(
    const std::vector<std::string>& source_ids) {
  if (source_ids.empty() || source_ids.size() > kMaxSourcesPerCall) {
    receiver_.ReportBadMessage("eg-welcome: bad number of import sources");
    return;
  }
  for (const std::string& id : source_ids) {
    if (!known_ids_.contains(id)) {
      receiver_.ReportBadMessage("eg-welcome: unknown import source");
      return;
    }
  }
  // Why: one import at a time; the page keeps its button off meanwhile.
  if (!pending_.empty()) {
    for (const std::string& id : source_ids) {
      page_->OnImportFinished(id, false);
    }
    return;
  }
  pending_.insert(source_ids.begin(), source_ids.end());
  batch_failed_ = false;
  std::vector<ImportChoice> choices;
  choices.reserve(source_ids.size());
  for (const std::string& id : source_ids) {
    ImportChoice choice;
    choice.source_id = id;
    auto it = csv_paths_.find(id);
    if (it != csv_paths_.end()) {
      choice.passwords_csv = it->second;
    }
    choices.push_back(std::move(choice));
  }
  importer_->Import(std::move(choices),
                    base::BindRepeating(&EgWelcomePageHandler::OnProgress,
                                        weak_factory_.GetWeakPtr()),
                    base::BindRepeating(&EgWelcomePageHandler::OnFinished,
                                        weak_factory_.GetWeakPtr()));
}

void EgWelcomePageHandler::FinishWelcome(bool use_online_services,
                                         FinishWelcomeCallback callback) {
  // Why Helium's prefs: its startup check (onboarding-page.patch, pointed at
  // chrome://eg-welcome by webui/eg-welcome-page.patch) opens this page until
  // helium.completed_onboarding is true, and helium.services.user_consented
  // gates Helium's online services. helium.services.enabled is left as is.
  SetWelcomePrefs(use_online_services, profile_);
  for (const base::FilePath& path : imported_profiles_) {
    SetWelcomePrefsAtPath(path, use_online_services);
  }
  std::move(callback).Run();
}

void EgWelcomePageHandler::FileSelected(const ui::SelectedFileInfo& file,
                                        int index) {
  csv_paths_[dialog_source_id_] = file.path();
  dialog_ = nullptr;
  std::move(dialog_callback_).Run(CsvName(dialog_source_id_));
}

void EgWelcomePageHandler::FileSelectionCanceled() {
  // Why keep the old choice: cancelling the picker is not "remove the file".
  dialog_ = nullptr;
  std::move(dialog_callback_).Run(CsvName(dialog_source_id_));
}

void EgWelcomePageHandler::OnSources(GetChromeProfilesCallback callback,
                                     std::vector<ChromeSource> sources) {
  std::vector<eg::mojom::ChromeProfileSourcePtr> out;
  out.reserve(sources.size());
  for (ChromeSource& source : sources) {
    known_ids_.insert(source.source_id);
    auto item = eg::mojom::ChromeProfileSource::New();
    item->source_id = std::move(source.source_id);
    item->name = std::move(source.name);
    // Build 6 (D11): the Google e-mail shown under the profile, or "".
    item->email = std::move(source.email);
    out.push_back(std::move(item));
  }
  std::move(callback).Run(std::move(out));
}

void EgWelcomePageHandler::OnProgress(const std::string& source_id,
                                      uint8_t percent) {
  page_->OnImportProgress(source_id, percent);
}

void EgWelcomePageHandler::OnFinished(const std::string& source_id,
                                      bool success,
                                      const base::FilePath& profile_path) {
  if (success && !profile_path.empty()) {
    imported_profiles_.push_back(profile_path);
    SetWelcomePrefsAtPath(profile_path, std::nullopt);
  }
  batch_failed_ |= !success;
  pending_.erase(source_id);
  // Why: after a fully successful import the first-run page has done its
  // main job, so a restart before Done does not show it again.
  if (pending_.empty() && !batch_failed_) {
    SetWelcomePrefs(std::nullopt, profile_);
  }
  page_->OnImportFinished(source_id, success);
}

std::string EgWelcomePageHandler::CsvName(const std::string& source_id) const {
  auto it = csv_paths_.find(source_id);
  return it == csv_paths_.end() ? std::string()
                                : it->second.BaseName().AsUTF8Unsafe();
}

}  // namespace eg::welcome
