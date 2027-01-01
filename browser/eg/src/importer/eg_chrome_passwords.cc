// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_passwords.h"

#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "components/password_manager/core/browser/import/csv_password.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/password_manager/core/common/password_manager_constants.h"
#include "url/gurl.h"

namespace eg::importer {

namespace constants = password_manager::constants;
using password_manager::CSVPassword;
using password_manager::PasswordForm;

std::string GetWebSignonRealm(const GURL& url) {
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  replacements.ClearQuery();
  replacements.ClearRef();
  replacements.SetPathStr("/");
  return url.ReplaceComponents(replacements).spec();
}

std::optional<PasswordForm> ToImportedPasswordForm(
    const CSVPassword& csv_password) {
  // Why these checks: the same rows Chromium's PasswordImporter refuses, so
  // an import here never stores what chrome://password-manager would not.
  if (csv_password.GetParseStatus() != CSVPassword::Status::kOK) {
    return std::nullopt;
  }
  const std::string& password = csv_password.GetPassword();
  if (password.empty() ||
      password.size() >
          static_cast<size_t>(constants::kMaxPasswordLengthForImport) ||
      csv_password.GetUsername().size() >
          static_cast<size_t>(constants::kMaxUsernameLengthForImport) ||
      csv_password.GetNote().size() >
          static_cast<size_t>(constants::kMaxPasswordNoteLength)) {
    return std::nullopt;
  }
  if (!csv_password.GetURL().has_value()) {
    return std::nullopt;
  }
  const GURL& url = csv_password.GetURL().value();
  // Why web only: Android app logins ("android://") have no use on Windows.
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() ||
      url.spec().size() >
          static_cast<size_t>(constants::kMaxUrlLengthForImport)) {
    return std::nullopt;
  }

  PasswordForm form;
  form.scheme = PasswordForm::Scheme::kHtml;
  form.url = url;
  form.signon_realm = GetWebSignonRealm(url);
  form.username_value = base::UTF8ToUTF16(csv_password.GetUsername());
  form.password_value =
      password_manager::PasswordString(base::UTF8ToUTF16(password));
  if (!csv_password.GetNote().empty()) {
    form.SetNoteWithEmptyUniqueDisplayName(
        base::UTF8ToUTF16(csv_password.GetNote()));
  }
  form.type = PasswordForm::Type::kImported;
  form.in_store = PasswordForm::Store::kProfileStore;
  form.date_created = base::Time::Now();
  form.date_password_modified = form.date_created;
  return form;
}

}  // namespace eg::importer
