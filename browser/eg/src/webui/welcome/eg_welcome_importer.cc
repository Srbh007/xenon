// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/welcome/eg_welcome_importer.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/eg/importer/eg_chrome_import.h"
#include "chrome/browser/eg/importer/eg_chrome_sources.h"

namespace eg::welcome {

namespace {

class ChromeProfilesImporter : public WelcomeImporter {
 public:
  ChromeProfilesImporter() = default;

  ChromeProfilesImporter(const ChromeProfilesImporter&) = delete;
  ChromeProfilesImporter& operator=(const ChromeProfilesImporter&) = delete;

  ~ChromeProfilesImporter() override = default;

  // WelcomeImporter:
  void GetChromeProfiles(SourcesCallback callback) override {
    eg::FindChromeProfiles(base::BindOnce(&ChromeProfilesImporter::OnFound,
                                          weak_factory_.GetWeakPtr(),
                                          std::move(callback)));
  }

  void Import(std::vector<ImportChoice> choices,
              ProgressCallback progress,
              FinishedCallback finished) override {
    std::vector<eg::ChromeImportRequest> requests;
    requests.reserve(choices.size());
    for (ImportChoice& choice : choices) {
      eg::ChromeImportRequest request;
      request.source_id = std::move(choice.source_id);
      request.passwords_csv = std::move(choice.passwords_csv);
      requests.push_back(std::move(request));
    }
    finished_ = std::move(finished);
    progress_ = std::move(progress);
    // Why the ids first: a refused start still answers every choice.
    std::vector<std::string> ids;
    for (const eg::ChromeImportRequest& request : requests) {
      ids.push_back(request.source_id);
    }
    // Why weak pointers: the import keeps running if the page closes; it
    // then has nobody to tell.
    const bool started = eg::ImportChromeProfiles(
        std::move(requests),
        base::BindRepeating(&ChromeProfilesImporter::OnProgress,
                            weak_factory_.GetWeakPtr()),
        base::BindRepeating(&ChromeProfilesImporter::OnResult,
                            weak_factory_.GetWeakPtr()),
        base::DoNothing());
    if (!started) {
      for (const std::string& id : ids) {
        finished_.Run(id, false, base::FilePath());
      }
    }
  }

 private:
  void OnFound(SourcesCallback callback,
               std::vector<eg::importer::ChromeProfileSource> found) {
    std::vector<ChromeSource> sources;
    sources.reserve(found.size());
    for (eg::importer::ChromeProfileSource& source : found) {
      sources.push_back({std::move(source.source_id), std::move(source.name),
                         std::move(source.email)});
    }
    std::move(callback).Run(std::move(sources));
  }

  void OnProgress(const std::string& source_id, int percent) {
    if (progress_) {
      progress_.Run(source_id,
                    static_cast<uint8_t>(percent < 0     ? 0
                                         : percent > 100 ? 100
                                                         : percent));
    }
  }

  void OnResult(const eg::ChromeImportResult& result) {
    if (finished_) {
      finished_.Run(result.source_id, result.success, result.profile_path);
    }
  }

  ProgressCallback progress_;
  FinishedCallback finished_;
  base::WeakPtrFactory<ChromeProfilesImporter> weak_factory_{this};
};

}  // namespace

// static
std::unique_ptr<WelcomeImporter> WelcomeImporter::Create() {
  return std::make_unique<ChromeProfilesImporter>();
}

}  // namespace eg::welcome
