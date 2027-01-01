// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_sources.h"

#include <stdint.h>

#include <utility>

#include "base/files/file_util.h"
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

bool IsSafeProfileDirName(std::string_view dir_name) {
  if (dir_name.empty() || dir_name == "." || dir_name == "..") {
    return false;
  }
  // Why ':' too: on Windows "C:x" is a drive-relative path.
  return dir_name.find_first_of("/\\:") == std::string_view::npos;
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
    source.name = *name;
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
