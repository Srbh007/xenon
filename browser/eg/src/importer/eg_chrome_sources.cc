// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_sources.h"

#include <stdint.h>

#include <utility>

#include "base/files/file_util.h"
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

namespace {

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
  const base::ListValue profiles = GetChromeSourceProfiles(
      user_data_dir.AppendASCII(kChromeLocalStateFile));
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
    sources.push_back(std::move(source));
  }
  return sources;
}

std::vector<ChromeProfileSource> FindChromeProfilesOnDisk() {
  return FindChromeProfilesIn(GetChromeUserDataFolder());
}

}  // namespace eg::importer
