// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12, F30): finds every Google Chrome profile on
// this PC. Built on Helium's Brave importer helpers (GetChromeSourceProfiles()
// reads Chrome's Local State profile.info_cache, ChromeImporterCanImport()
// checks the files). Blocking file reads: call on a MayBlock sequence only.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_

#include <stddef.h>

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

// Longest profile name the import gives a Xenon profile (UTF-16 units).
inline constexpr size_t kMaxProfileNameLength = 100;
// Longest Chrome profile folder name accepted.
inline constexpr size_t kMaxProfileDirNameLength = 64;

// True if `dir_name` is one plain folder name: not empty, at most
// kMaxProfileDirNameLength, no path separator or character Windows refuses,
// no control character, no trailing dot or space, not a Windows device name
// (CON, NUL, COM1...). Why: the name comes from Chrome's Local State
// (another program's file) and from the page, and must never walk out of the
// Chrome user data folder or open a device.
bool IsSafeProfileDirName(std::string_view dir_name);

// The name a Xenon profile gets for a Chrome profile: `name` trimmed and cut
// to kMaxProfileNameLength, or `fallback` (the folder name) when empty.
std::string NormalizeProfileName(std::string_view name,
                                 std::string_view fallback);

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
