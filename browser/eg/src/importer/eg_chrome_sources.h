// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12, F30): finds every Google Chrome profile on
// this PC. Built on Helium's Brave importer helpers (GetChromeSourceProfiles()
// reads Chrome's Local State profile.info_cache, ChromeImporterCanImport()
// checks the files). Blocking file reads: call on a MayBlock sequence only.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"

namespace eg::importer {

// One Chrome profile found on disk.
struct ChromeProfileSource {
  ChromeProfileSource();
  ChromeProfileSource(const ChromeProfileSource&);
  ChromeProfileSource& operator=(const ChromeProfileSource&);
  ~ChromeProfileSource();

  // Chrome's profile folder name ("Default", "Profile 2"). The opaque id the
  // welcome and profiles pages pass back (eg.mojom ChromeProfileSource).
  std::string source_id;
  // The name Chrome shows for the profile (UTF-8). The Xenon profile gets it.
  std::string name;
  // Full path of the Chrome profile folder.
  base::FilePath path;
  bool has_bookmarks = false;
  bool has_history = false;
  // Chrome's "Web Data" database, which holds the saved addresses.
  bool has_addresses = false;
};

// Chrome's file names inside a profile folder.
inline constexpr base::FilePath::CharType kChromeWebDataFile[] =
    FILE_PATH_LITERAL("Web Data");

// True if `dir_name` is one plain folder name: not empty, no path separator,
// not "." or "..". Why: the name comes from Chrome's Local State (another
// program's file) and from the page, and must never walk out of the Chrome
// user data folder.
bool IsSafeProfileDirName(std::string_view dir_name);

// Lists the Chrome profiles under `user_data_dir` (the folder holding Chrome's
// "Local State"), in Local State order, keeping only those with something to
// import. Empty when the folder or Local State is missing. Blocking.
std::vector<ChromeProfileSource> FindChromeProfilesIn(
    const base::FilePath& user_data_dir);

// FindChromeProfilesIn() for Google Chrome (stable) of this Windows user.
// Blocking.
std::vector<ChromeProfileSource> FindChromeProfilesOnDisk();

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_
