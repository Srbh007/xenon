// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import (P2-12, F30): turns rows of a Chrome password CSV
// export into saved passwords. Why CSV: Chrome encrypts passwords on Windows
// (app-bound) so no other program can read Login Data, and Helium's importer
// drops the password type. The user exports each Chrome profile
// (chrome://password-manager/settings, OS prompt) and the welcome or
// profiles page hands the file over. The CSV is parsed by Chromium's
// sandboxed CSV parser service; this file only checks and converts its rows.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_PASSWORDS_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_PASSWORDS_H_

#include <stdint.h>

#include <optional>
#include <string>

#include "components/password_manager/core/browser/password_form.h"

class GURL;

namespace password_manager {
class CSVPassword;
}  // namespace password_manager

namespace eg::importer {

// Largest CSV read, the same cap as Chromium's own password import.
inline constexpr int64_t kMaxPasswordsCsvBytes = 1000 * 1024;

// The signon realm of a web login: scheme, host and port with a "/" path
// (user info, query and fragment dropped), as Chromium stores HTML forms.
std::string GetWebSignonRealm(const GURL& url);

// Converts one parsed CSV row into a PasswordForm for the profile store
// (type kImported), or std::nullopt when the row must be skipped: a parse
// error, no password, a field longer than Chromium's import limits, or a URL
// that is not http or https.
std::optional<password_manager::PasswordForm> ToImportedPasswordForm(
    const password_manager::CSVPassword& csv_password);

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_PASSWORDS_H_
