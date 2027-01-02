// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_sources.h"

#include <stdint.h>

#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/threading/scoped_blocking_call.h"
#include "base/values.h"
#include "chrome/common/importer/chrome_importer_utils.h"
#include "chrome/common/importer/importer_constants.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "components/user_data_importer/common/importer_type.h"

namespace eg::importer {

ChromeProfileSource::ChromeProfileSource() = default;
ChromeProfileSource::ChromeProfileSource(const ChromeProfileSource&) = default;
ChromeProfileSource& ChromeProfileSource::operator=(
    const ChromeProfileSource&) = default;
ChromeProfileSource::~ChromeProfileSource() = default;

ChromeIdentity::ChromeIdentity() = default;
ChromeIdentity::ChromeIdentity(const ChromeIdentity&) = default;
ChromeIdentity& ChromeIdentity::operator=(const ChromeIdentity&) = default;
ChromeIdentity::~ChromeIdentity() = default;

namespace {

// Chrome's per-profile settings file (account_info lives there).
constexpr base::FilePath::CharType kChromePreferencesFile[] =
    FILE_PATH_LITERAL("Preferences");

// Reads a JSON dict file of at most kMaxChromeJsonFileBytes. Why the
// max-size read: another program's file, never loaded past the cap.
// base::ReadFileToStringWithMaxSize opens it shared (Chrome may be running)
// and read only.
std::optional<base::DictValue> ReadJsonDictFile(const base::FilePath& path) {
  std::string data;
  if (!base::ReadFileToStringWithMaxSize(path, &data,
                                         kMaxChromeJsonFileBytes)) {
    return std::nullopt;
  }
  return base::JSONReader::ReadDict(data, base::JSON_PARSE_RFC);
}

// The string `key` of `dict`, or "".
std::string_view FindStringOrEmpty(const base::DictValue& dict,
                                   std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? std::string_view(*value) : std::string_view();
}

// Fills the empty fields of `identity` from the profile's Preferences
// account_info[0] (a web sign-in leaves user_name empty in Local State).
// Parse errors are ignored.
void ReadAccountInfoFallback(const base::FilePath& profile_dir,
                             ChromeIdentity& identity) {
  std::optional<base::DictValue> prefs =
      ReadJsonDictFile(profile_dir.Append(kChromePreferencesFile));
  if (!prefs) {
    return;
  }
  const base::ListValue* accounts = prefs->FindList("account_info");
  if (!accounts || accounts->empty()) {
    return;
  }
  const base::DictValue* first = accounts->front().GetIfDict();
  if (!first) {
    return;
  }
  identity.email = NormalizeEmail(FindStringOrEmpty(*first, "email"));
  if (identity.name.empty()) {
    identity.name =
        NormalizeProfileName(FindStringOrEmpty(*first, "full_name"), "");
  }
  if (identity.given_name.empty()) {
    identity.given_name =
        NormalizeProfileName(FindStringOrEmpty(*first, "given_name"), "");
  }
}

// Windows reserved device names; "CON" or "con.txt" opens a device, not a
// folder.
constexpr std::string_view kDeviceNames[] = {
    "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
    "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
    "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};

}  // namespace

bool IsSafeProfileDirName(std::string_view dir_name) {
  if (dir_name.empty() || dir_name.size() > kMaxProfileDirNameLength) {
    return false;
  }
  // Why: Windows drops trailing dots and spaces, so "Default." would name
  // the same folder as "Default" (and "." / ".." end in a dot too).
  if (dir_name.back() == '.' || dir_name.back() == ' ') {
    return false;
  }
  for (char c : dir_name) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
      return false;
    }
  }
  // Why ':' too: on Windows "C:x" is a drive-relative path; the rest are
  // characters Windows refuses in a file name.
  if (dir_name.find_first_of("/\\:<>\"|?*") != std::string_view::npos) {
    return false;
  }
  const std::string_view stem = dir_name.substr(0, dir_name.find('.'));
  for (std::string_view device : kDeviceNames) {
    if (base::EqualsCaseInsensitiveASCII(stem, device)) {
      return false;
    }
  }
  return true;
}

std::string NormalizeProfileName(std::string_view name,
                                 std::string_view fallback) {
  std::u16string name16 = base::UTF8ToUTF16(
      base::TrimWhitespaceASCII(name, base::TRIM_ALL));
  if (name16.empty()) {
    return std::string(fallback);
  }
  if (name16.size() > kMaxProfileNameLength) {
    name16.resize(kMaxProfileNameLength);
    // Why: never leave half of a surrogate pair at the end.
    if ((name16.back() & 0xFC00) == 0xD800) {
      name16.pop_back();
    }
  }
  return base::UTF16ToUTF8(name16);
}

std::string NormalizeEmail(std::string_view email) {
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(email, base::TRIM_ALL);
  const size_t at = trimmed.find('@');
  if (trimmed.empty() || trimmed.size() > kMaxEmailLength ||
      at == std::string_view::npos || at == 0 || at + 1 == trimmed.size()) {
    return std::string();
  }
  for (char c : trimmed) {
    if (static_cast<unsigned char>(c) <= 0x20 || c == 0x7f) {
      return std::string();
    }
  }
  return std::string(trimmed);
}

std::map<std::string, ChromeIdentity> ReadChromeIdentities(
    const base::FilePath& local_state) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  std::map<std::string, ChromeIdentity> identities;
  if (local_state.empty()) {
    return identities;
  }
  std::optional<base::DictValue> root = ReadJsonDictFile(local_state);
  if (!root) {
    return identities;
  }
  const base::DictValue* info_cache =
      root->FindDictByDottedPath("profile.info_cache");
  if (!info_cache) {
    return identities;
  }
  const base::FilePath user_data_dir = local_state.DirName();
  for (const auto [id, value] : *info_cache) {
    const base::DictValue* entry = value.GetIfDict();
    if (!entry || !IsSafeProfileDirName(id)) {
      continue;
    }
    const base::FilePath profile_dir =
        user_data_dir.Append(base::FilePath::FromUTF8Unsafe(id));
    ChromeIdentity identity;
    identity.email = NormalizeEmail(FindStringOrEmpty(*entry, "user_name"));
    identity.name =
        NormalizeProfileName(FindStringOrEmpty(*entry, "gaia_name"), "");
    identity.given_name =
        NormalizeProfileName(FindStringOrEmpty(*entry, "gaia_given_name"), "");
    if (identity.email.empty()) {
      ReadAccountInfoFallback(profile_dir, identity);
    }
    const std::string_view picture =
        FindStringOrEmpty(*entry, "gaia_picture_file_name");
    // Why the folder-name check: the name comes from another program's file
    // and must stay one plain file inside the profile folder.
    if (IsSafeProfileDirName(picture) &&
        base::EndsWith(picture, ".png",
                       base::CompareCase::INSENSITIVE_ASCII)) {
      const base::FilePath picture_path =
          profile_dir.Append(base::FilePath::FromUTF8Unsafe(picture));
      if (base::PathExists(picture_path)) {
        identity.picture_path = picture_path;
      }
    }
    if (identity.email.empty() && identity.name.empty() &&
        identity.picture_path.empty()) {
      continue;
    }
    identities.emplace(id, std::move(identity));
  }
  return identities;
}

std::vector<ChromeProfileSource> FindChromeProfilesIn(
    const base::FilePath& user_data_dir) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  std::vector<ChromeProfileSource> sources;
  if (user_data_dir.empty()) {
    return sources;
  }
  // Helium's reader of Local State profile.info_cache: one {id, name} dict
  // per profile (plus a fake "" entry when none is found, dropped below).
  const base::FilePath local_state =
      user_data_dir.AppendASCII(kChromeLocalStateFile);
  const base::ListValue profiles = GetChromeSourceProfiles(local_state);
  // Why a second read of Local State: Helium's list has only {id, name}.
  const std::map<std::string, ChromeIdentity> identities =
      ReadChromeIdentities(local_state);
  for (const base::Value& value : profiles) {
    const base::DictValue* dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString("id");
    const std::string* name = dict->FindString("name");
    if (!id || !name || !IsSafeProfileDirName(*id)) {
      continue;
    }
    ChromeProfileSource source;
    source.source_id = *id;
    source.name = NormalizeProfileName(*name, *id);
    source.path = user_data_dir.Append(base::FilePath::FromUTF8Unsafe(*id));

    uint16_t items = user_data_importer::NONE;
    // Why ignore the result: it is false when only addresses exist, which
    // we still import; the bits say what the Helium importer can bring.
    ChromeImporterCanImport(source.path, user_data_importer::TYPE_CHROME,
                            &items);
    source.has_bookmarks = (items & user_data_importer::FAVORITES) != 0;
    source.has_history = (items & user_data_importer::HISTORY) != 0;
    source.has_addresses =
        base::PathExists(source.path.Append(kChromeWebDataFile));
    if (!source.has_bookmarks && !source.has_history &&
        !source.has_addresses) {
      continue;
    }
    auto identity = identities.find(*id);
    if (identity != identities.end()) {
      source.email = identity->second.email;
      source.gaia_name = identity->second.name;
      source.gaia_given_name = identity->second.given_name;
      source.picture_path = identity->second.picture_path;
    }
    sources.push_back(std::move(source));
  }
  return sources;
}

std::vector<ChromeProfileSource> FindChromeProfilesOnDisk() {
  return FindChromeProfilesIn(GetChromeUserDataFolder());
}

}  // namespace eg::importer
