// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Parses the reply of https://accounts.google.com/ListAccounts?json=standard
// (B6-D10), and builds the sign-in tab URL (B6-D11). Pure: no browser, no
// network. Never logs names or emails.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_LIST_ACCOUNTS_PARSER_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_LIST_ACCOUNTS_PARSER_H_

#include <optional>
#include <string>
#include <string_view>

namespace eg::google_account {

struct ListedGoogleAccount {
  ListedGoogleAccount();
  ListedGoogleAccount(const ListedGoogleAccount&);
  ListedGoogleAccount& operator=(const ListedGoogleAccount&);
  ~ListedGoogleAccount();

  // Empty when the reply has no name (MISSING-1).
  std::string name;
  std::string email;
  // An https://*.googleusercontent.com URL asking for a 256 px square, or
  // empty when the reply has none or an unsafe one.
  std::string photo_url;
};

// The first signed-in account of `json`:
//   ["gaia.l.a.r",[["gaia.l.a",1,"Name","a@b.com","https://lh3...=s48-c",
//                   1,1,0,null,1,"<id>",...], ...]]
// An XSSI prefix line ")]}'" is skipped. The first entry whose [3] is a
// string containing '@' (and that is not marked signed out, [14] == 1) wins;
// [2] and [4] are optional. nullopt when no entry qualifies or the JSON is
// malformed.
std::optional<ListedGoogleAccount> ParseFirstListedAccount(
    std::string_view json);

// `url` when it is https on a *.googleusercontent.com host, with a trailing
// "=s<digits>" / "=s<digits>-c" or a "/s<digits>-c/" path part rewritten to
// "s256-c" (a URL without a size part is kept as it is); "" for any other
// URL. Exposed for the unit test.
std::string SanitizePhotoUrl(std::string_view url);

// The one-time sign-in tab of an imported profile (B6-D11):
// https://accounts.google.com/ServiceLogin?Email=<escaped email>&continue=
// https%3A%2F%2Fmail.google.com%2Fmail%2F. "" for an email without '@'.
std::string BuildServiceLoginUrl(std::string_view email);

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_LIST_ACCOUNTS_PARSER_H_
