// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_list_accounts_parser.h"

#include <stddef.h>

#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace eg::google_account {

namespace {

// Google's ListAccounts reply starts with this line to stop XSSI reads.
constexpr std::string_view kXssiPrefix = ")]}'";
constexpr std::string_view kPhotoHostSuffix = ".googleusercontent.com";
constexpr std::string_view kPhotoSize = "s256-c";
constexpr std::string_view kServiceLoginPrefix =
    "https://accounts.google.com/ServiceLogin?Email=";
constexpr std::string_view kServiceLoginContinue =
    "&continue=https%3A%2F%2Fmail.google.com%2Fmail%2F";

// Field positions of one account entry of the json=standard reply.
constexpr size_t kNameIndex = 2;
constexpr size_t kEmailIndex = 3;
constexpr size_t kPhotoIndex = 4;
constexpr size_t kSignedOutIndex = 14;

// Limits so a broken or hostile reply cannot fill Local State.
constexpr size_t kMaxEmailBytes = 320;
constexpr size_t kMaxNameBytes = 256;
constexpr size_t kMaxPhotoUrlBytes = 2048;

bool IsDigits(std::string_view text) {
  if (text.empty()) {
    return false;
  }
  for (char c : text) {
    if (!base::IsAsciiDigit(c)) {
      return false;
    }
  }
  return true;
}

// True for "s<digits>" or "s<digits>-c".
bool IsSizeToken(std::string_view token) {
  if (token.size() < 2 || token.front() != 's') {
    return false;
  }
  token.remove_prefix(1);
  if (token.ends_with("-c")) {
    token.remove_suffix(2);
  }
  return IsDigits(token);
}

std::string OptionalString(const base::ListValue& entry,
                           size_t index,
                           size_t max_bytes) {
  if (entry.size() <= index) {
    return std::string();
  }
  const std::string* value = entry[index].GetIfString();
  if (!value || value->size() > max_bytes) {
    return std::string();
  }
  return *value;
}

}  // namespace

ListedGoogleAccount::ListedGoogleAccount() = default;
ListedGoogleAccount::ListedGoogleAccount(const ListedGoogleAccount&) = default;
ListedGoogleAccount& ListedGoogleAccount::operator=(
    const ListedGoogleAccount&) = default;
ListedGoogleAccount::~ListedGoogleAccount() = default;

std::string SanitizePhotoUrl(std::string_view url) {
  if (url.empty() || url.size() > kMaxPhotoUrlBytes) {
    return std::string();
  }
  const GURL gurl(url);
  if (!gurl.is_valid() || !gurl.SchemeIs(url::kHttpsScheme)) {
    return std::string();
  }
  const std::string_view host = gurl.host();
  if (host.size() <= kPhotoHostSuffix.size() ||
      !host.ends_with(kPhotoHostSuffix)) {
    return std::string();
  }
  std::string spec = gurl.spec();

  // "...=s48-c" / "...=s96" at the end.
  const size_t equals = spec.rfind('=');
  if (equals != std::string::npos &&
      IsSizeToken(std::string_view(spec).substr(equals + 1))) {
    spec.replace(equals + 1, std::string::npos, kPhotoSize);
    return spec;
  }

  // ".../s96-c/photo.jpg" (older photo URLs).
  size_t start = spec.find("/s");
  while (start != std::string::npos) {
    const size_t end = spec.find('/', start + 1);
    if (end == std::string::npos) {
      break;
    }
    const std::string_view token =
        std::string_view(spec).substr(start + 1, end - start - 1);
    if (token.ends_with("-c") && IsSizeToken(token)) {
      spec.replace(start + 1, token.size(), kPhotoSize);
      return spec;
    }
    start = spec.find("/s", end);
  }
  return spec;
}

std::string BuildServiceLoginUrl(std::string_view email) {
  if (email.empty() || email.size() > kMaxEmailBytes ||
      email.find('@') == std::string_view::npos) {
    return std::string();
  }
  return base::StrCat({kServiceLoginPrefix,
                       base::EscapeQueryParamValue(email, /*use_plus=*/true),
                       kServiceLoginContinue});
}

std::optional<ListedGoogleAccount> ParseFirstListedAccount(
    std::string_view json) {
  if (json.starts_with(kXssiPrefix)) {
    const size_t newline = json.find('\n');
    json = newline == std::string_view::npos ? std::string_view()
                                             : json.substr(newline + 1);
  }
  const std::optional<base::Value> root =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  const base::ListValue* top = root ? root->GetIfList() : nullptr;
  if (!top || top->size() < 2) {
    VLOG(1) << "EG Google account: ListAccounts reply is not a list";
    return std::nullopt;
  }
  const base::ListValue* accounts = (*top)[1].GetIfList();
  if (!accounts) {
    VLOG(1) << "EG Google account: ListAccounts reply has no accounts";
    return std::nullopt;
  }
  for (const base::Value& value : *accounts) {
    const base::ListValue* entry = value.GetIfList();
    if (!entry) {
      continue;
    }
    const std::string email =
        OptionalString(*entry, kEmailIndex, kMaxEmailBytes);
    if (email.find('@') == std::string::npos) {
      continue;
    }
    if (entry->size() > kSignedOutIndex &&
        (*entry)[kSignedOutIndex].GetIfInt().value_or(0) == 1) {
      continue;
    }
    ListedGoogleAccount account;
    account.email = email;
    account.name = OptionalString(*entry, kNameIndex, kMaxNameBytes);
    account.photo_url = SanitizePhotoUrl(
        OptionalString(*entry, kPhotoIndex, kMaxPhotoUrlBytes));
    return account;
  }
  VLOG(1) << "EG Google account: no signed-in account in " << accounts->size()
          << " entries";
  return std::nullopt;
}

}  // namespace eg::google_account
