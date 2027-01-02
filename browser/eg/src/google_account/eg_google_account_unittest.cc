// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the ListAccounts parser and the Google account fields of
// EgProfileMeta (B6-D10, D11). Pure: no browser, no network.

#include <optional>
#include <string>

#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/google_account/eg_list_accounts_parser.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::google_account {

namespace {

constexpr char kGoodReply[] =
    R"(["gaia.l.a.r",[["gaia.l.a",1,"Asha Rao","asha@example.com",)"
    R"("https://lh3.googleusercontent.com/a/ACg8ocK=s48-c",1,1,0,null,1,)"
    R"("1234567890",null,null,null,0],)"
    R"(["gaia.l.a",1,"Second","second@example.com",)"
    R"("https://lh3.googleusercontent.com/a/B=s48-c",1,1,0,null,1,"42"]]])";

// --- ParseFirstListedAccount ---

TEST(EgListAccountsParserTest, GoodReplyGivesTheFirstAccount) {
  const std::optional<ListedGoogleAccount> account =
      ParseFirstListedAccount(kGoodReply);
  ASSERT_TRUE(account);
  EXPECT_EQ("Asha Rao", account->name);
  EXPECT_EQ("asha@example.com", account->email);
  EXPECT_EQ("https://lh3.googleusercontent.com/a/ACg8ocK=s256-c",
            account->photo_url);
}

TEST(EgListAccountsParserTest, XssiPrefixIsSkipped) {
  const std::string reply = std::string(")]}'\n") + kGoodReply;
  const std::optional<ListedGoogleAccount> account =
      ParseFirstListedAccount(reply);
  ASSERT_TRUE(account);
  EXPECT_EQ("asha@example.com", account->email);
}

TEST(EgListAccountsParserTest, MissingNameIsEmpty) {
  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,null,"a@b.com",)"
      R"("https://lh3.googleusercontent.com/x=s48-c"]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("", account->name);
  EXPECT_EQ("a@b.com", account->email);
  EXPECT_EQ("https://lh3.googleusercontent.com/x=s256-c", account->photo_url);
}

TEST(EgListAccountsParserTest, MissingPhotoIsEmpty) {
  // The entry ends right after the email: [4] does not exist.
  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,"Name","a@b.com"]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("Name", account->name);
  EXPECT_EQ("", account->photo_url);
}

TEST(EgListAccountsParserTest, NonStringFieldsAreEmpty) {
  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,7,"a@b.com",{"x":1}]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("", account->name);
  EXPECT_EQ("a@b.com", account->email);
  EXPECT_EQ("", account->photo_url);
}

TEST(EgListAccountsParserTest, NonStringEmailEntryIsSkipped) {
  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,"X",5],)"
      R"(["gaia.l.a",1,"Y","y@b.com"]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("y@b.com", account->email);
}

TEST(EgListAccountsParserTest, EmailWithoutAtIsSkipped) {
  EXPECT_FALSE(ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,"Name","not-an-email"]]])"));
}

TEST(EgListAccountsParserTest, SignedOutEntryIsSkipped) {
  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,"Old","old@b.com",null,1,1,0,null,)"
      R"(1,"1",null,null,null,1],["gaia.l.a",1,"New","new@b.com"]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("new@b.com", account->email);
}

TEST(EgListAccountsParserTest, EmptyListGivesNothing) {
  EXPECT_FALSE(ParseFirstListedAccount(R"(["gaia.l.a.r",[]])"));
}

TEST(EgListAccountsParserTest, MalformedRepliesGiveNothing) {
  EXPECT_FALSE(ParseFirstListedAccount(""));
  EXPECT_FALSE(ParseFirstListedAccount("not json"));
  EXPECT_FALSE(ParseFirstListedAccount("{}"));
  EXPECT_FALSE(ParseFirstListedAccount(R"(["gaia.l.a.r"])"));
  EXPECT_FALSE(ParseFirstListedAccount(R"(["gaia.l.a.r",{}])"));
  EXPECT_FALSE(ParseFirstListedAccount(")]}'"));
}

// --- SanitizePhotoUrl ---

TEST(EgListAccountsParserTest, PhotoSizeIsRewrittenTo256) {
  EXPECT_EQ("https://lh3.googleusercontent.com/a/X=s256-c",
            SanitizePhotoUrl("https://lh3.googleusercontent.com/a/X=s96-c"));
  EXPECT_EQ("https://lh3.googleusercontent.com/a/X=s256-c",
            SanitizePhotoUrl("https://lh3.googleusercontent.com/a/X=s48"));
  EXPECT_EQ(
      "https://lh3.googleusercontent.com/-ab/AAA/s256-c/photo.jpg",
      SanitizePhotoUrl(
          "https://lh3.googleusercontent.com/-ab/AAA/s96-c/photo.jpg"));
  // No size part: kept as it is.
  EXPECT_EQ("https://lh3.googleusercontent.com/a/X",
            SanitizePhotoUrl("https://lh3.googleusercontent.com/a/X"));
}

TEST(EgListAccountsParserTest, NonGoogleusercontentPhotoIsRejected) {
  EXPECT_EQ("", SanitizePhotoUrl("https://evil.example/a=s48-c"));
  EXPECT_EQ("", SanitizePhotoUrl("https://googleusercontent.com/a=s48-c"));
  EXPECT_EQ("",
            SanitizePhotoUrl("https://lh3.googleusercontent.com.evil.example/"
                             "a=s48-c"));
  EXPECT_EQ("", SanitizePhotoUrl("http://lh3.googleusercontent.com/a=s48-c"));
  EXPECT_EQ("", SanitizePhotoUrl("javascript:alert(1)"));
  EXPECT_EQ("", SanitizePhotoUrl(""));

  const std::optional<ListedGoogleAccount> account = ParseFirstListedAccount(
      R"(["gaia.l.a.r",[["gaia.l.a",1,"N","a@b.com","https://x.test/p"]]])");
  ASSERT_TRUE(account);
  EXPECT_EQ("", account->photo_url);
}

// --- BuildServiceLoginUrl ---

TEST(EgListAccountsParserTest, ServiceLoginUrlEscapesTheEmail) {
  EXPECT_EQ(
      "https://accounts.google.com/ServiceLogin?Email=a%2Bb%40c.com"
      "&continue=https%3A%2F%2Fmail.google.com%2Fmail%2F",
      BuildServiceLoginUrl("a+b@c.com"));
  EXPECT_EQ("", BuildServiceLoginUrl(""));
  EXPECT_EQ("", BuildServiceLoginUrl("no-at"));
}

// --- EgProfileMeta ---

class EgGoogleAccountMetaTest : public testing::Test {
 protected:
  void SetUp() override {
    local_state_.registry()->RegisterDictionaryPref(pref_names::kProfiles);
  }

  TestingPrefServiceSimple local_state_;
};

TEST_F(EgGoogleAccountMetaTest, ReadOfMissingProfileIsEmpty) {
  const GoogleAccountMeta meta = ReadGoogleAccountMeta(local_state_, "p1");
  EXPECT_EQ("", meta.email);
  EXPECT_EQ("", meta.name);
  EXPECT_EQ("", meta.avatar_source);
  EXPECT_TRUE(meta.checked_at.is_null());
  EXPECT_FALSE(meta.signin_prompted);
  EXPECT_EQ("", ReadGoogleAccountMeta(local_state_, "").email);
}

TEST_F(EgGoogleAccountMetaTest, RoundTripKeepsOtherKeys) {
  {
    ScopedDictPrefUpdate update(&local_state_, pref_names::kProfiles);
    update->EnsureDict("p1")->Set("color", "#112233");
    update->EnsureDict("p1")->Set(kImportedFromKey, "Default");
  }
  WriteGoogleIdentity(local_state_, "p1", "a@b.com", "Asha", "A");
  SetMetaString(local_state_, "p1", kGooglePhotoUrlKey,
                "https://lh3.googleusercontent.com/a=s256-c");
  SetMetaString(local_state_, "p1", kAvatarSourceKey, kAvatarSourceGoogle);
  SetMetaBool(local_state_, "p1", kSigninPromptedKey, true);
  const base::Time when = base::Time::FromMillisecondsSinceUnixEpoch(
      1767225600000.0);  // 2026-01-01
  SetCheckedAt(local_state_, "p1", when);

  const GoogleAccountMeta meta = ReadGoogleAccountMeta(local_state_, "p1");
  EXPECT_EQ("a@b.com", meta.email);
  EXPECT_EQ("Asha", meta.name);
  EXPECT_EQ("A", meta.given_name);
  EXPECT_EQ("https://lh3.googleusercontent.com/a=s256-c", meta.photo_url);
  EXPECT_EQ("google", meta.avatar_source);
  EXPECT_EQ(when, meta.checked_at);
  EXPECT_TRUE(meta.signin_prompted);

  const base::DictValue* dict =
      local_state_.GetDict(pref_names::kProfiles).FindDict("p1");
  ASSERT_TRUE(dict);
  EXPECT_EQ("#112233", *dict->FindString("color"));
  EXPECT_EQ("Default", GetMetaString(local_state_, "p1", kImportedFromKey));
}

TEST_F(EgGoogleAccountMetaTest, EmptyEmailWritesNothing) {
  WriteGoogleIdentity(local_state_, "p1", "a@b.com", "Asha", "");
  WriteGoogleIdentity(local_state_, "p1", "", "Other", "O");
  const GoogleAccountMeta meta = ReadGoogleAccountMeta(local_state_, "p1");
  EXPECT_EQ("a@b.com", meta.email);
  EXPECT_EQ("Asha", meta.name);
  EXPECT_EQ("", meta.given_name);
}

TEST_F(EgGoogleAccountMetaTest, EmptyNameRemovesIt) {
  WriteGoogleIdentity(local_state_, "p1", "a@b.com", "Asha", "A");
  WriteGoogleIdentity(local_state_, "p1", "c@d.com", "", "");
  const GoogleAccountMeta meta = ReadGoogleAccountMeta(local_state_, "p1");
  EXPECT_EQ("c@d.com", meta.email);
  EXPECT_EQ("", meta.name);
  EXPECT_EQ("", meta.given_name);
}

TEST_F(EgGoogleAccountMetaTest, EmptyProfileIdIsIgnored) {
  WriteGoogleIdentity(local_state_, "", "a@b.com", "Asha", "");
  SetMetaString(local_state_, "", kAvatarSourceKey, kAvatarSourceUser);
  SetMetaBool(local_state_, "", kSigninPromptedKey, true);
  SetCheckedAt(local_state_, "", base::Time::Now());
  EXPECT_TRUE(local_state_.GetDict(pref_names::kProfiles).empty());
}

TEST_F(EgGoogleAccountMetaTest, EmptyStringRemovesKey) {
  SetMetaString(local_state_, "p1", kAvatarSourceKey, kAvatarSourceUser);
  EXPECT_EQ("user", GetMetaString(local_state_, "p1", kAvatarSourceKey));
  SetMetaString(local_state_, "p1", kAvatarSourceKey, "");
  EXPECT_EQ("", GetMetaString(local_state_, "p1", kAvatarSourceKey));
  EXPECT_FALSE(local_state_.GetDict(pref_names::kProfiles)
                   .FindDict("p1")
                   ->contains(kAvatarSourceKey));
}

}  // namespace

}  // namespace eg::google_account
