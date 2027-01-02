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

#include <map>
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
  // The Google account of the Chrome profile (ChromeIdentity below), empty
  // when the profile is not signed in. Build 6 (D11).
  std::string email;
  std::string gaia_name;
  std::string gaia_given_name;
  // Chrome's local copy of the account photo; empty when there is none.
  base::FilePath picture_path;
};

// The Google account Chrome knows for one profile: Local State
// profile.info_cache.<id> (user_name, gaia_name, gaia_given_name,
// gaia_picture_file_name), and, when user_name is empty (web sign-in only),
// the profile's Preferences account_info[0] (email, full_name, given_name).
// Every field is validated; an invalid one is left empty.
struct ChromeIdentity {
  ChromeIdentity();
  ChromeIdentity(const ChromeIdentity&);
  ChromeIdentity& operator=(const ChromeIdentity&);
  ~ChromeIdentity();

  // At most kMaxEmailLength, with an '@'.
  std::string email;
  // Trimmed, at most kMaxProfileNameLength UTF-16 units.
  std::string name;
  std::string given_name;
  // <Chrome profile>/<gaia_picture_file_name> when that file exists.
  base::FilePath picture_path;
};

// Chrome's file names inside a profile folder.
inline constexpr base::FilePath::CharType kChromeWebDataFile[] =
    FILE_PATH_LITERAL("Web Data");

// Longest profile name the import gives a Xenon profile (UTF-16 units).
inline constexpr size_t kMaxProfileNameLength = 100;
// Longest Chrome profile folder name accepted.
inline constexpr size_t kMaxProfileDirNameLength = 64;
// Longest e-mail address kept (RFC 5321 path limit).
inline constexpr size_t kMaxEmailLength = 254;
// Largest Chrome Local State or Preferences file read.
inline constexpr size_t kMaxChromeJsonFileBytes = 16 * 1024 * 1024;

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

// `email` when it is at most kMaxEmailLength and has an '@' (after trimming
// whitespace), else "".
std::string NormalizeEmail(std::string_view email);

// Reads the Google accounts of every Chrome profile from Chrome's
// `local_state` file (and, for profiles without a user_name, from
// <DirName(local_state)>/<id>/Preferences), keyed by profile folder name.
// Only safe folder names (IsSafeProfileDirName) are kept; profiles with no
// email, name or picture are left out. Read only: nothing in Chrome's folder
// is written. Missing or malformed files give an empty map. Blocking.
std::map<std::string, ChromeIdentity> ReadChromeIdentities(
    const base::FilePath& local_state);

// Lists the Chrome profiles under `user_data_dir` (the folder holding Chrome's
// "Local State"), in Local State order, keeping only those with something to
// import, each with its ChromeIdentity. Empty when the folder or Local State
// is missing. Blocking.
std::vector<ChromeProfileSource> FindChromeProfilesIn(
    const base::FilePath& user_data_dir);

// FindChromeProfilesIn() for Google Chrome (stable) of this Windows user.
// Blocking.
std::vector<ChromeProfileSource> FindChromeProfilesOnDisk();

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_SOURCES_H_
