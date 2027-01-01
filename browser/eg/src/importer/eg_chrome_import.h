// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12, F30): imports every Google Chrome profile
// on this PC in one go. For each Chrome profile in Chrome's Local State a new
// Xenon profile with the same name is created (it gets its own
// eg_profile_id), then bookmarks and history come over through Helium's Brave
// importer (utility process), passwords from the profile's CSV export when
// the caller gives one, and saved addresses from Chrome's Web Data.
// Profiles are imported one after another, so only one importer process runs
// at a time. The one entry point for chrome://eg-welcome (lane P2-15) and
// chrome://eg-profiles (P2-14). UI thread only.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_H_

#include <stddef.h>

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "chrome/browser/eg/importer/eg_chrome_sources.h"

namespace eg {

// One Chrome profile to import.
struct ChromeImportRequest {
  // ChromeProfileSource::source_id from FindChromeProfiles().
  std::string source_id;
  // Optional: the profile's password CSV export. Empty: no passwords.
  base::FilePath passwords_csv;
};

// What happened to one Chrome profile.
struct ChromeImportResult {
  ChromeImportResult();
  ChromeImportResult(const ChromeImportResult&);
  ChromeImportResult& operator=(const ChromeImportResult&);
  ~ChromeImportResult();

  std::string source_id;
  // False when the Xenon profile could not be created, the source id was not
  // found, or the importer process brought nothing back. Passwords and
  // addresses that fail do not make it false; their counts stay 0.
  bool success = false;
  // The new Xenon profile (empty when it was not created).
  std::string eg_profile_id;
  base::FilePath profile_path;
  size_t passwords_imported = 0;
  size_t addresses_imported = 0;
};

using FindChromeProfilesCallback =
    base::OnceCallback<void(std::vector<importer::ChromeProfileSource>)>;
// `percent` is 0 to 100 for `source_id` (eg.mojom OnImportProgress).
using ChromeImportProgressCallback =
    base::RepeatingCallback<void(const std::string& source_id, int percent)>;
// Runs once per requested profile, in request order (OnImportFinished).
using ChromeImportResultCallback =
    base::RepeatingCallback<void(const ChromeImportResult& result)>;

// Lists the Chrome profiles that have something to import. The disk is read
// on the thread pool; `callback` runs on the UI thread.
void FindChromeProfiles(FindChromeProfilesCallback callback);

// Imports the chosen Chrome profiles, each into a new Xenon profile.
// `on_progress` and `on_result` may run many times; `on_done` runs once
// after the last profile. Returns false, running nothing, when an import is
// already in progress (one at a time).
bool ImportChromeProfiles(std::vector<ChromeImportRequest> requests,
                          ChromeImportProgressCallback on_progress,
                          ChromeImportResultCallback on_result,
                          base::OnceClosure on_done);

// ImportChromeProfiles() for every profile FindChromeProfiles() finds,
// without passwords (they need a CSV per profile).
bool ImportAllChromeProfiles(ChromeImportProgressCallback on_progress,
                             ChromeImportResultCallback on_result,
                             base::OnceClosure on_done);

// True while an import runs (the pages disable their import button).
bool IsChromeImportRunning();

}  // namespace eg

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_IMPORT_H_
