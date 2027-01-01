// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12, F30): reads the saved addresses from a
// Chrome profile's "Web Data" database. Why our own reader: Helium's Brave
// importer brings bookmarks and history only, and Chromium's importer has no
// address type. Addresses are plain text in Web Data (unlike passwords), in
// the same `addresses` + `address_type_tokens` tables Chromium 159 writes.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_ADDRESSES_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_ADDRESSES_H_

#include <stddef.h>

#include <vector>

#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"

namespace base {
class FilePath;
}  // namespace base

namespace eg::importer {

// Most addresses taken from one Chrome profile; the rest are dropped. Why:
// a cap on what another program's file can make us allocate and write.
inline constexpr size_t kMaxImportedAddresses = 1000;
// Longest field value kept (UTF-16 units); longer values are dropped. The SQL
// also reads at most 5000 address rows and 100 fields per address.
inline constexpr size_t kMaxAddressValueLength = 1024;

// Reads the addresses in the SQLite file at `web_data_path`. Works on a
// temporary copy, so Chrome may stay open. Each address gets a new guid and
// becomes a local address (kLocalOrSyncable): Chrome's account addresses
// belong to a Google account Xenon does not use. Chrome's synthetic
// name-and-email entry (kAccountNameEmail) is skipped. Empty on any error.
// Blocking: call on a MayBlock sequence.
std::vector<autofill::AutofillProfile> ReadChromeAddresses(
    const base::FilePath& web_data_path);

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_ADDRESSES_H_
