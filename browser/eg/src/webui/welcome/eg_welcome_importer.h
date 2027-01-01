// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The importer behind chrome://eg-welcome's main action, "Import from
// Chrome" (P2-15). The page handler only talks to this interface, so the
// multi-profile importer (P2-12, profiles/chrome-multi-import.patch) replaces
// the default by calling WelcomeImporter::SetFactory() once at startup; no
// page code changes.
//
// The default (CreateDefaultWelcomeImporter) finds Chrome profiles with
// Chromium's ImporterList and imports each chosen one into the profile that
// owns the page, one at a time, through Helium's Chrome importer
// (BraveExternalProcessImporterHost).

#ifndef CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_
#define CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_

#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"

class Profile;

namespace eg::welcome {

// One Chrome profile found on this PC (eg.mojom.ChromeProfileSource).
struct ChromeSource {
  // Opaque; only meaningful to the importer that returned it.
  std::string source_id;
  // What the page shows, for example "Work".
  std::string name;
};

class WelcomeImporter {
 public:
  using SourcesCallback =
      base::OnceCallback<void(std::vector<ChromeSource> sources)>;
  // `percent` is 0 to 100.
  using ProgressCallback =
      base::RepeatingCallback<void(const std::string& source_id,
                                   uint8_t percent)>;
  using FinishedCallback =
      base::RepeatingCallback<void(const std::string& source_id,
                                   bool success)>;
  using Factory =
      base::RepeatingCallback<std::unique_ptr<WelcomeImporter>(Profile*)>;

  virtual ~WelcomeImporter() = default;

  // Replies once with every Chrome profile found (possibly none).
  virtual void GetChromeProfiles(SourcesCallback callback) = 0;

  // Imports each source. `finished` runs exactly once per id, also for an
  // unknown id (success false). `progress` may run any number of times
  // before it. Neither runs after this object is destroyed.
  virtual void Import(const std::vector<std::string>& source_ids,
                      ProgressCallback progress,
                      FinishedCallback finished) = 0;

  // The importer for the page of `profile`: the factory set with
  // SetFactory(), or the default one.
  static std::unique_ptr<WelcomeImporter> Create(Profile* profile);

  // Why a factory and not a subclass hook: the P2-12 importer lives in its
  // own patch and target; it registers here on the UI thread at startup.
  // A null factory restores the default.
  static void SetFactory(Factory factory);
};

// The Chromium ImporterList based importer described above.
std::unique_ptr<WelcomeImporter> CreateDefaultWelcomeImporter(
    Profile* profile);

}  // namespace eg::welcome

#endif  // CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_
