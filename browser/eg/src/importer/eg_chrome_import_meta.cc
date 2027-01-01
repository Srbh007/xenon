// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_import_meta.h"

namespace eg::importer {

std::string FindProfileImportedFrom(const base::DictValue& profiles_meta,
                                    std::string_view source_id,
                                    const std::vector<std::string>& live_ids) {
  if (source_id.empty()) {
    return std::string();
  }
  for (const std::string& id : live_ids) {
    const base::DictValue* meta = profiles_meta.FindDict(id);
    if (!meta) {
      continue;
    }
    const std::string* imported_from = meta->FindString(kImportedFromKey);
    if (imported_from && *imported_from == source_id) {
      return id;
    }
  }
  return std::string();
}

bool WasImported(const base::DictValue& profiles_meta,
                 std::string_view eg_profile_id) {
  const base::DictValue* meta = profiles_meta.FindDict(eg_profile_id);
  return meta && meta->FindString(kImportedFromKey);
}

bool GetMetaFlag(const base::DictValue& profiles_meta,
                 std::string_view eg_profile_id,
                 std::string_view key) {
  const base::DictValue* meta = profiles_meta.FindDict(eg_profile_id);
  return meta && meta->FindBool(key).value_or(false);
}

}  // namespace eg::importer
