// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_addresses.h"

#include <optional>
#include <string>
#include <utility>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/threading/scoped_blocking_call.h"
#include "base/uuid.h"
#include "chrome/common/importer/scoped_copy_file.h"
#include "components/autofill/core/browser/country_type.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_structured_address_component.h"
#include "components/autofill/core/browser/field_types.h"
#include "sql/database.h"
#include "sql/statement.h"

namespace eg::importer {

namespace {

using autofill::AutofillProfile;

// One address_type_tokens row that passed validation.
struct TypeToken {
  autofill::FieldType type;
  std::u16string value;
  autofill::VerificationStatus status;
};

// Reads the valid type tokens of one address. Why validate: the values come
// from another program's file, and an unknown or deprecated type must not
// reach AutofillProfile (same rule as Chromium's AddressAutofillTable).
std::vector<TypeToken> ReadTypeTokens(sql::Database& db,
                                      const std::string& guid) {
  std::vector<TypeToken> tokens;
  sql::Statement s(db.GetUniqueStatement(
      "SELECT type, value, verification_status FROM address_type_tokens "
      "WHERE guid = ? LIMIT 100"));
  s.BindString(0, guid);
  while (s.Step()) {
    std::optional<autofill::FieldType> type =
        autofill::ToSafeFieldType(s.ColumnInt(0));
    if (!type || !AutofillProfile::kDatabaseStoredTypes.contains(*type)) {
      continue;
    }
    std::u16string value = s.ColumnString16(1);
    if (value.size() > kMaxAddressValueLength) {
      continue;
    }
    std::optional<autofill::VerificationStatus> status =
        autofill::ToSafeVerificationStatus(s.ColumnInt(2));
    tokens.push_back(
        {*type, std::move(value),
         status.value_or(autofill::VerificationStatus::kNoStatus)});
  }
  return tokens;
}

// True for the record types that are real addresses the user saved.
bool IsImportableRecordType(int raw_record_type) {
  return raw_record_type ==
             static_cast<int>(AutofillProfile::RecordType::kLocalOrSyncable) ||
         raw_record_type ==
             static_cast<int>(AutofillProfile::RecordType::kAccount) ||
         raw_record_type ==
             static_cast<int>(AutofillProfile::RecordType::kAccountHome) ||
         raw_record_type ==
             static_cast<int>(AutofillProfile::RecordType::kAccountWork);
}

}  // namespace

std::vector<AutofillProfile> ReadChromeAddresses(
    const base::FilePath& web_data_path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  std::vector<AutofillProfile> addresses;
  if (!base::PathExists(web_data_path)) {
    return addresses;
  }
  // Why a copy: Chrome keeps its open databases locked.
  ScopedCopyFile copy(web_data_path);
  if (!copy.copy_success()) {
    LOG(WARNING) << "EG Chrome import: could not copy Web Data";
    return addresses;
  }
  // Why read-only: nothing is written to the copy, and SQLite then never
  // makes a -journal file next to it (ScopedCopyFile deletes only the copy).
  sql::Database db(sql::DatabaseOptions().set_read_only(true),
                   sql::Database::Tag("Web"));
  // Why: a damaged or foreign file is an expected case here (another
  // program's file), not a bug; reads then fail and nothing is imported.
  db.set_error_callback(
      base::BindRepeating([](int error, sql::Statement* statement) {
        LOG(WARNING) << "EG Chrome import: Web Data read error " << error;
      }));
  if (!db.Open(copy.copied_file_path())) {
    LOG(WARNING) << "EG Chrome import: could not open Web Data";
    return addresses;
  }
  // Why check: an older Chrome keeps addresses in other tables; then there
  // is nothing we can read safely, and the import goes on without them.
  if (!db.DoesTableExist("addresses") ||
      !db.DoesTableExist("address_type_tokens")) {
    return addresses;
  }

  sql::Statement s(db.GetUniqueStatement(
      "SELECT guid, record_type FROM addresses LIMIT 5000"));
  while (s.Step() && addresses.size() < kMaxImportedAddresses) {
    if (!IsImportableRecordType(s.ColumnInt(1))) {
      continue;
    }
    std::vector<TypeToken> tokens = ReadTypeTokens(db, s.ColumnString(0));
    if (tokens.empty()) {
      continue;
    }
    std::u16string country;
    for (const TypeToken& token : tokens) {
      if (token.type == autofill::ADDRESS_HOME_COUNTRY) {
        country = token.value;
      }
    }
    AutofillProfile profile(
        base::Uuid::GenerateRandomV4().AsLowercaseString(),
        AutofillProfile::RecordType::kLocalOrSyncable,
        autofill::AddressCountryCode(base::UTF16ToUTF8(country)));
    for (const TypeToken& token : tokens) {
      profile.SetRawInfoWithVerificationStatus(token.type, token.value,
                                               token.status);
    }
    // Why: completes the structured name and address trees, as Chromium does
    // after reading a profile from its own database.
    profile.FinalizeAfterImport();
    addresses.push_back(std::move(profile));
  }
  return addresses;
}

}  // namespace eg::importer
