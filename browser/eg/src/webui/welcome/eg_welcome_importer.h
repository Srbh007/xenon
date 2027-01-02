// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The importer behind chrome://eg-welcome's main action, "Import from
// Chrome" (P2-15). The page handler talks only to this interface; the one
// implementation wraps the P2-12 Chrome import (chrome/browser/eg/importer),
// which makes one Xenon profile per Chrome profile. Tests can give the
// handler their own WelcomeImporter.

#ifndef CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_
#define CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_

#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"

namespace eg::welcome {

// One Chrome profile found on this PC (eg.mojom.ChromeProfileSource).
struct ChromeSource {
  // Opaque; only meaningful to the importer that returned it.
  std::string source_id;
  // What the page shows, for example "Work".
  std::string name;
  // Build 6 (D11): the Google e-mail of that Chrome profile, or "".
  std::string email;
};

// One Chrome profile the user chose to import.
struct ImportChoice {
  std::string source_id;
  // That profile's password CSV export; empty imports no passwords.
  base::FilePath passwords_csv;
};

class WelcomeImporter {
 public:
  using SourcesCallback =
      base::OnceCallback<void(std::vector<ChromeSource> sources)>;
  // `percent` is 0 to 100.
  using ProgressCallback =
      base::RepeatingCallback<void(const std::string& source_id,
                                   uint8_t percent)>;
  // `profile_path` is the Xenon profile the source went into (empty when
  // none was created).
  using FinishedCallback =
      base::RepeatingCallback<void(const std::string& source_id,
                                   bool success,
                                   const base::FilePath& profile_path)>;

  virtual ~WelcomeImporter() = default;

  // Replies once with every Chrome profile found (possibly none).
  virtual void GetChromeProfiles(SourcesCallback callback) = 0;

  // Imports each choice. `finished` runs exactly once per choice (success
  // false when another import is already running). `progress` may run any
  // number of times before it. Neither runs after this object is destroyed.
  virtual void Import(std::vector<ImportChoice> choices,
                      ProgressCallback progress,
                      FinishedCallback finished) = 0;

  // The P2-12 based importer.
  static std::unique_ptr<WelcomeImporter> Create();
};

}  // namespace eg::welcome

#endif  // CHROME_BROWSER_EG_WEBUI_WELCOME_EG_WELCOME_IMPORTER_H_
