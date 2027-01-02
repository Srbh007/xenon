// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the Chrome import readers (P2-12). Fixtures only: every Chrome
// folder, Local State and Web Data here is written into a temp folder by the
// test; nothing reads a real Chrome profile.

#include <stdint.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/importer/eg_chrome_addresses.h"
#include "chrome/browser/eg/importer/eg_chrome_email_backfill.h"
#include "chrome/browser/eg/importer/eg_chrome_import_meta.h"
#include "chrome/browser/eg/importer/eg_chrome_passwords.h"
#include "chrome/browser/eg/importer/eg_chrome_sources.h"
#include "components/autofill/core/browser/data_model/addresses/autofill_profile.h"
#include "components/autofill/core/browser/field_types.h"
#include "components/password_manager/core/browser/import/csv_password.h"
#include "components/password_manager/core/browser/password_form.h"
#include "sql/database.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/codec/png_codec.h"
#include "url/gurl.h"

namespace eg::importer {

namespace {

using password_manager::CSVPassword;

// A fake Chrome user data folder: Local State names four profiles, of which
// two have files to import and one is a path-escape attempt.
constexpr char kLocalStateJson[] = R"({
  "profile": {
    "info_cache": {
      "Default": {"name": "Work"},
      "Profile 1": {"name": "Home"},
      "Profile 2": {"name": "Nothing here"},
      "..": {"name": "Escape"}
    }
  }
})";

bool WriteText(const base::FilePath& path, const std::string& text) {
  return base::CreateDirectory(path.DirName()) && base::WriteFile(path, text);
}

// Writes a Web Data file with the two address tables Chromium 159 uses.
bool WriteWebData(const base::FilePath& path) {
  sql::Database db(sql::Database::Tag("Test"));
  if (!base::CreateDirectory(path.DirName()) || !db.Open(path)) {
    return false;
  }
  auto token = [](const char* guid, autofill::FieldType type,
                  const char* value) {
    return std::string("INSERT INTO address_type_tokens VALUES ('") + guid +
           "', " + base::NumberToString(static_cast<int>(type)) + ", '" +
           value + "', 0, NULL)";
  };
  const std::string local = "11111111-1111-4111-8111-111111111111";
  const std::string name_email = "22222222-2222-4222-8222-222222222222";
  const std::string unknown = "33333333-3333-4333-8333-333333333333";
  const std::vector<std::string> statements = {
      "CREATE TABLE addresses (guid VARCHAR PRIMARY KEY, record_type INTEGER,"
      " use_count INTEGER, use_date INTEGER, date_modified INTEGER,"
      " language_code VARCHAR, label VARCHAR, initial_creator_id INTEGER)",
      "CREATE TABLE address_type_tokens (guid VARCHAR, type INTEGER,"
      " value VARCHAR, verification_status INTEGER, observations BLOB,"
      " PRIMARY KEY (guid, type))",
      "INSERT INTO addresses VALUES ('" + local + "', 0, 1, 0, 0, '', '', 0)",
      "INSERT INTO addresses VALUES ('" + name_email +
          "', 4, 1, 0, 0, '', '', 0)",
      "INSERT INTO addresses VALUES ('" + unknown + "', 1, 1, 0, 0, '', '', 0)",
      token(local.c_str(), autofill::NAME_FULL, "Test Person"),
      token(local.c_str(), autofill::ADDRESS_HOME_CITY, "Testville"),
      token(local.c_str(), autofill::ADDRESS_HOME_COUNTRY, "IN"),
      token(name_email.c_str(), autofill::NAME_FULL, "Account Person"),
      // A type number no Chromium knows: the row must be dropped.
      "INSERT INTO address_type_tokens VALUES ('" + unknown +
          "', 99999, 'x', 0, NULL)",
  };
  for (const std::string& statement : statements) {
    if (!db.Execute(statement)) {
      return false;
    }
  }
  return true;
}

}  // namespace

TEST(EgChromeSourcesTest, SafeProfileDirNames) {
  EXPECT_TRUE(IsSafeProfileDirName("Default"));
  EXPECT_TRUE(IsSafeProfileDirName("Profile 12"));
  EXPECT_FALSE(IsSafeProfileDirName(""));
  EXPECT_FALSE(IsSafeProfileDirName("."));
  EXPECT_FALSE(IsSafeProfileDirName(".."));
  EXPECT_FALSE(IsSafeProfileDirName("../Other"));
  EXPECT_FALSE(IsSafeProfileDirName("a\\b"));
  EXPECT_FALSE(IsSafeProfileDirName("C:x"));
  EXPECT_FALSE(IsSafeProfileDirName("Default."));
  EXPECT_FALSE(IsSafeProfileDirName("Default "));
  EXPECT_FALSE(IsSafeProfileDirName("Pro\tfile"));
  EXPECT_FALSE(IsSafeProfileDirName("a*b"));
  EXPECT_FALSE(IsSafeProfileDirName("CON"));
  EXPECT_FALSE(IsSafeProfileDirName("nul.txt"));
  EXPECT_FALSE(IsSafeProfileDirName("Com1"));
  EXPECT_TRUE(IsSafeProfileDirName("Console"));
  EXPECT_FALSE(IsSafeProfileDirName(std::string(65, 'a')));
}

TEST(EgChromeSourcesTest, NormalizesProfileNames) {
  EXPECT_EQ("Work", NormalizeProfileName("  Work  ", "Default"));
  EXPECT_EQ("Default", NormalizeProfileName("   ", "Default"));
  EXPECT_EQ(std::string(100, 'n'),
            NormalizeProfileName(std::string(150, 'n'), "Default"));
  // 99 letters then an emoji (a surrogate pair): the half pair is dropped.
  EXPECT_EQ(std::string(99, 'n'),
            NormalizeProfileName(std::string(99, 'n') + "\xF0\x9F\x98\x80",
                                 "Default"));
}

TEST(EgChromeSourcesTest, FindsOnlyProfilesWithData) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath root = dir.GetPath();
  ASSERT_TRUE(WriteText(root.AppendASCII("Local State"), kLocalStateJson));
  ASSERT_TRUE(WriteText(root.AppendASCII("Default").AppendASCII("Bookmarks"),
                        "{}"));
  ASSERT_TRUE(
      WriteText(root.AppendASCII("Profile 1").AppendASCII("History"), ""));
  ASSERT_TRUE(
      WriteText(root.AppendASCII("Profile 1").AppendASCII("Web Data"), ""));
  ASSERT_TRUE(base::CreateDirectory(root.AppendASCII("Profile 2")));

  std::vector<ChromeProfileSource> sources = FindChromeProfilesIn(root);
  ASSERT_EQ(2u, sources.size());
  EXPECT_EQ("Default", sources[0].source_id);
  EXPECT_EQ("Work", sources[0].name);
  EXPECT_TRUE(sources[0].has_bookmarks);
  EXPECT_FALSE(sources[0].has_history);
  EXPECT_FALSE(sources[0].has_addresses);
  EXPECT_EQ(root.AppendASCII("Default"), sources[0].path);
  EXPECT_EQ("Profile 1", sources[1].source_id);
  EXPECT_EQ("Home", sources[1].name);
  EXPECT_FALSE(sources[1].has_bookmarks);
  EXPECT_TRUE(sources[1].has_history);
  EXPECT_TRUE(sources[1].has_addresses);
}

TEST(EgChromeSourcesTest, MissingFolderFindsNothing) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  EXPECT_TRUE(FindChromeProfilesIn(dir.GetPath().AppendASCII("none")).empty());
  EXPECT_TRUE(FindChromeProfilesIn(base::FilePath()).empty());
}

TEST(EgChromeAddressesTest, ReadsLocalAndAccountAddressesOnly) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath web_data = dir.GetPath().AppendASCII("Web Data");
  ASSERT_TRUE(WriteWebData(web_data));

  std::vector<autofill::AutofillProfile> addresses =
      ReadChromeAddresses(web_data);
  // The name-and-email entry is skipped; the row with only an unknown type
  // has no tokens left.
  ASSERT_EQ(1u, addresses.size());
  const autofill::AutofillProfile& address = addresses[0];
  EXPECT_EQ(autofill::AutofillProfile::RecordType::kLocalOrSyncable,
            address.record_type());
  EXPECT_NE("11111111-1111-4111-8111-111111111111", address.guid());
  EXPECT_EQ(u"Testville", address.GetRawInfo(autofill::ADDRESS_HOME_CITY));
  EXPECT_EQ(u"IN", address.GetRawInfo(autofill::ADDRESS_HOME_COUNTRY));
}

TEST(EgChromeAddressesTest, MissingOrForeignFileReadsNothing) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  EXPECT_TRUE(
      ReadChromeAddresses(dir.GetPath().AppendASCII("missing")).empty());
  const base::FilePath junk = dir.GetPath().AppendASCII("Web Data");
  ASSERT_TRUE(WriteText(junk, "not a database"));
  EXPECT_TRUE(ReadChromeAddresses(junk).empty());
}

TEST(EgChromePasswordsTest, SignonRealmDropsPathAndUserInfo) {
  EXPECT_EQ("https://login.test/",
            GetWebSignonRealm(GURL("https://u:p@login.test/a/b?q=1#f")));
  EXPECT_EQ("http://login.test:8080/",
            GetWebSignonRealm(GURL("http://login.test:8080/x")));
}

TEST(EgChromePasswordsTest, ConvertsAValidRow) {
  CSVPassword row(GURL("https://login.test/signin?next=1"), "user", "secret",
                  "a note", CSVPassword::Status::kOK);
  std::optional<password_manager::PasswordForm> form =
      ToImportedPasswordForm(row);
  ASSERT_TRUE(form);
  EXPECT_EQ("https://login.test/", form->signon_realm);
  EXPECT_EQ(GURL("https://login.test/signin?next=1"), form->url);
  EXPECT_EQ(u"user", form->username_value);
  EXPECT_TRUE(form->password_value == u"secret");
  EXPECT_EQ(u"a note", form->GetNoteWithEmptyUniqueDisplayName());
  EXPECT_EQ(password_manager::PasswordForm::Type::kImported, form->type);
  EXPECT_EQ(password_manager::PasswordForm::Store::kProfileStore,
            form->in_store);
}

TEST(EgChromePasswordsTest, SkipsBadRows) {
  EXPECT_FALSE(ToImportedPasswordForm(
      CSVPassword(GURL("https://login.test/"), "user", "", "",
                  CSVPassword::Status::kOK)));
  EXPECT_FALSE(ToImportedPasswordForm(
      CSVPassword(GURL("https://login.test/"), "user", "secret", "",
                  CSVPassword::Status::kSyntaxError)));
  EXPECT_FALSE(ToImportedPasswordForm(
      CSVPassword(GURL("android://hash@com.app.test/"), "user", "secret", "",
                  CSVPassword::Status::kOK)));
  EXPECT_FALSE(ToImportedPasswordForm(
      CSVPassword(std::string("not a url"), "user", "secret", "",
                  CSVPassword::Status::kOK)));
  EXPECT_FALSE(ToImportedPasswordForm(CSVPassword(
      GURL("https://login.test/"), "user", std::string(1001, 'x'), "",
      CSVPassword::Status::kOK)));
}

TEST(EgChromeImportMetaTest, FindsTheProfileAnEarlierImportMade) {
  base::DictValue meta;
  meta.Set("id-work", base::DictValue().Set(kImportedFromKey, "Default"));
  meta.Set("id-home", base::DictValue().Set(kImportedFromKey, "Profile 1"));
  meta.Set("id-gone", base::DictValue().Set(kImportedFromKey, "Profile 2"));
  meta.Set("id-plain", base::DictValue().Set("color", "#336699"));
  const std::vector<std::string> live = {"id-work", "id-home", "id-plain"};

  EXPECT_EQ("id-home", FindProfileImportedFrom(meta, "Profile 1", live));
  EXPECT_EQ("id-work", FindProfileImportedFrom(meta, "Default", live));
  // The profile it went to was deleted: a new import, not a merge.
  EXPECT_EQ("", FindProfileImportedFrom(meta, "Profile 2", live));
  EXPECT_EQ("", FindProfileImportedFrom(meta, "Profile 9", live));
  EXPECT_EQ("", FindProfileImportedFrom(meta, "", live));

  EXPECT_TRUE(WasImported(meta, "id-work"));
  meta.EnsureDict("id-work")->Set(kBookmarksImportedKey, true);
  EXPECT_TRUE(GetMetaFlag(meta, "id-work", kBookmarksImportedKey));
  EXPECT_FALSE(GetMetaFlag(meta, "id-work", kHistoryImportedKey));
  EXPECT_FALSE(GetMetaFlag(meta, "id-missing", kBookmarksImportedKey));
  EXPECT_FALSE(WasImported(meta, "id-plain"));
  EXPECT_FALSE(WasImported(meta, "id-missing"));
}

namespace {

// Build 6 (D11): Chrome's Google accounts. Local State entries: a synced
// profile, a web sign-in only profile (user_name empty, Preferences
// fallback), one whose Preferences is malformed, one whose account_info is
// empty, an invalid e-mail, a non-dict entry, a path-escape id and a picture
// name that tries to leave the profile folder.
constexpr char kIdentityLocalStateJson[] = R"({
  "profile": {
    "info_cache": {
      "Default": {"name": "Work", "user_name": " ana@example.com ",
                  "gaia_name": "  Ana Silva  ", "gaia_given_name": "Ana",
                  "gaia_picture_file_name": "Google Profile Picture.png"},
      "Profile 1": {"name": "Home", "user_name": ""},
      "Profile 2": {"name": "Broken", "user_name": ""},
      "Profile 3": {"name": "Empty", "user_name": ""},
      "Profile 4": {"name": "Bad", "user_name": "not-an-email",
                    "gaia_name": "Bad Mail"},
      "Profile 5": "not a dict",
      "Profile 6": {"name": "Pic", "user_name": "pic@example.com",
                    "gaia_picture_file_name": "..\\Evil.png"},
      "Profile 7": {"name": "No pic", "user_name": "nopic@example.com",
                    "gaia_picture_file_name": "Google Profile Picture.png"},
      "..": {"name": "Escape", "user_name": "escape@example.com"}
    }
  }
})";

// Writes a real `side` x `side` PNG to `path`.
bool WritePng(const base::FilePath& path, int side) {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(side, side);
  bitmap.eraseColor(SK_ColorBLUE);
  std::optional<std::vector<uint8_t>> png =
      gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, /*discard_transparency=*/true);
  return png && base::CreateDirectory(path.DirName()) &&
         base::WriteFile(path, *png);
}

}  // namespace

TEST(EgChromeIdentityTest, NormalizesEmails) {
  EXPECT_EQ("a@b.c", NormalizeEmail("  a@b.c "));
  EXPECT_EQ("", NormalizeEmail("no-at-sign"));
  EXPECT_EQ("", NormalizeEmail("@b.c"));
  EXPECT_EQ("", NormalizeEmail("a@"));
  EXPECT_EQ("", NormalizeEmail("a b@c.d"));
  EXPECT_EQ("", NormalizeEmail(""));
  const std::string local(250, 'x');
  EXPECT_EQ(local + "@b.c", NormalizeEmail(local + "@b.c"));  // 254 chars
  EXPECT_EQ("", NormalizeEmail(local + "@bb.c"));  // 255 chars
}

TEST(EgChromeIdentityTest, ReadsLocalStateAndPreferencesFallback) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath root = dir.GetPath();
  const base::FilePath local_state = root.AppendASCII("Local State");
  ASSERT_TRUE(WriteText(local_state, kIdentityLocalStateJson));
  ASSERT_TRUE(WritePng(root.AppendASCII("Default")
                           .AppendASCII("Google Profile Picture.png"),
                       2));
  ASSERT_TRUE(WritePng(root.AppendASCII("Evil.png"), 2));
  ASSERT_TRUE(WriteText(
      root.AppendASCII("Profile 1").AppendASCII("Preferences"),
      R"({"account_info": [{"email": "web@example.com",
          "full_name": "Web User", "given_name": "Web"},
          {"email": "second@example.com"}]})"));
  ASSERT_TRUE(WriteText(
      root.AppendASCII("Profile 2").AppendASCII("Preferences"), "{not json"));
  ASSERT_TRUE(
      WriteText(root.AppendASCII("Profile 3").AppendASCII("Preferences"),
                R"({"account_info": []})"));

  const std::map<std::string, ChromeIdentity> ids =
      ReadChromeIdentities(local_state);

  ASSERT_TRUE(ids.contains("Default"));
  EXPECT_EQ("ana@example.com", ids.at("Default").email);
  EXPECT_EQ("Ana Silva", ids.at("Default").name);
  EXPECT_EQ("Ana", ids.at("Default").given_name);
  EXPECT_EQ(root.AppendASCII("Default").AppendASCII(
                "Google Profile Picture.png"),
            ids.at("Default").picture_path);

  // Web sign-in only: the first account_info entry.
  ASSERT_TRUE(ids.contains("Profile 1"));
  EXPECT_EQ("web@example.com", ids.at("Profile 1").email);
  EXPECT_EQ("Web User", ids.at("Profile 1").name);
  EXPECT_EQ("Web", ids.at("Profile 1").given_name);
  EXPECT_TRUE(ids.at("Profile 1").picture_path.empty());

  // Malformed Preferences, empty account_info: nothing known, left out.
  EXPECT_FALSE(ids.contains("Profile 2"));
  EXPECT_FALSE(ids.contains("Profile 3"));

  // Invalid e-mail dropped, the name kept.
  ASSERT_TRUE(ids.contains("Profile 4"));
  EXPECT_EQ("", ids.at("Profile 4").email);
  EXPECT_EQ("Bad Mail", ids.at("Profile 4").name);

  EXPECT_FALSE(ids.contains("Profile 5"));
  EXPECT_FALSE(ids.contains(".."));

  // A picture name with a path, and a missing picture: no picture.
  ASSERT_TRUE(ids.contains("Profile 6"));
  EXPECT_TRUE(ids.at("Profile 6").picture_path.empty());
  ASSERT_TRUE(ids.contains("Profile 7"));
  EXPECT_EQ("nopic@example.com", ids.at("Profile 7").email);
  EXPECT_TRUE(ids.at("Profile 7").picture_path.empty());
}

TEST(EgChromeIdentityTest, MissingOrMalformedLocalStateReadsNothing) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath root = dir.GetPath();
  EXPECT_TRUE(ReadChromeIdentities(root.AppendASCII("Local State")).empty());
  EXPECT_TRUE(ReadChromeIdentities(base::FilePath()).empty());
  ASSERT_TRUE(WriteText(root.AppendASCII("Local State"), "[1, 2]"));
  EXPECT_TRUE(ReadChromeIdentities(root.AppendASCII("Local State")).empty());
  // No info_cache.
  ASSERT_TRUE(WriteText(root.AppendASCII("Local State"),
                        R"({"profile": {"last_used": "Default"}})"));
  EXPECT_TRUE(ReadChromeIdentities(root.AppendASCII("Local State")).empty());
}

TEST(EgChromeIdentityTest, FindChromeProfilesCarriesTheEmail) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath root = dir.GetPath();
  ASSERT_TRUE(WriteText(root.AppendASCII("Local State"),
                        kIdentityLocalStateJson));
  ASSERT_TRUE(WriteText(root.AppendASCII("Default").AppendASCII("Bookmarks"),
                        "{}"));
  ASSERT_TRUE(WriteText(
      root.AppendASCII("Profile 4").AppendASCII("Bookmarks"), "{}"));

  std::vector<ChromeProfileSource> sources = FindChromeProfilesIn(root);
  ASSERT_EQ(2u, sources.size());
  EXPECT_EQ("Default", sources[0].source_id);
  EXPECT_EQ("ana@example.com", sources[0].email);
  EXPECT_EQ("Ana Silva", sources[0].gaia_name);
  EXPECT_EQ("Ana", sources[0].gaia_given_name);
  EXPECT_EQ("Profile 4", sources[1].source_id);
  EXPECT_EQ("", sources[1].email);
  EXPECT_TRUE(sources[1].picture_path.empty());
}

TEST(EgChromeBackfillTest, ComputesOnlyImportedProfilesWithoutEmail) {
  std::map<std::string, ChromeIdentity> ids;
  ids["Default"].email = "ana@example.com";
  ids["Default"].name = "Ana Silva";
  ids["Default"].given_name = "Ana";
  ids["Default"].picture_path =
      base::FilePath(FILE_PATH_LITERAL("pic.png"));
  ids["Profile 1"].email = "web@example.com";
  ids["Profile 4"].name = "No e-mail";

  base::DictValue meta;
  meta.Set("id-work", base::DictValue().Set(kImportedFromKey, "Default"));
  meta.Set("id-has", base::DictValue()
                         .Set(kImportedFromKey, "Profile 1")
                         .Set(google_account::kGoogleEmailKey, "x@y.z"));
  meta.Set("id-plain", base::DictValue().Set("color", "#336699"));
  meta.Set("id-noid", base::DictValue().Set(kImportedFromKey, "Profile 4"));
  meta.Set("id-unknown", base::DictValue().Set(kImportedFromKey, "Profile 9"));
  meta.Set("id-bad", "not a dict");

  const std::vector<BackfillItem> items = ComputeBackfill(meta, ids);
  ASSERT_EQ(1u, items.size());
  EXPECT_EQ("id-work", items[0].eg_profile_id);
  EXPECT_EQ("ana@example.com", items[0].email);
  EXPECT_EQ("Ana Silva", items[0].name);
  EXPECT_EQ("Ana", items[0].given_name);
  EXPECT_EQ(base::FilePath(FILE_PATH_LITERAL("pic.png")),
            items[0].picture_path);

  // An empty google_email is backfilled.
  meta.EnsureDict("id-has")->Set(google_account::kGoogleEmailKey, "");
  EXPECT_EQ(2u, ComputeBackfill(meta, ids).size());
  EXPECT_TRUE(ComputeBackfill(base::DictValue(), ids).empty());
  EXPECT_TRUE(ComputeBackfill(meta, {}).empty());
}

TEST(EgChromeBackfillTest, ReadsOnlySmallValidPictures) {
  base::ScopedTempDir dir;
  ASSERT_TRUE(dir.CreateUniqueTempDir());
  const base::FilePath root = dir.GetPath();
  const base::FilePath good = root.AppendASCII("good.png");
  ASSERT_TRUE(WritePng(good, 2));
  const SkBitmap bitmap = ReadChromePicture(good);
  ASSERT_FALSE(bitmap.isNull());
  EXPECT_EQ(2, bitmap.width());
  EXPECT_EQ(2, bitmap.height());

  // Missing file, empty path, not a PNG, too large a side.
  EXPECT_TRUE(ReadChromePicture(root.AppendASCII("missing.png")).isNull());
  EXPECT_TRUE(ReadChromePicture(base::FilePath()).isNull());
  ASSERT_TRUE(WriteText(root.AppendASCII("text.png"), "not a png at all, no"));
  EXPECT_TRUE(ReadChromePicture(root.AppendASCII("text.png")).isNull());
  const base::FilePath big = root.AppendASCII("big.png");
  ASSERT_TRUE(WritePng(big, static_cast<int>(kMaxPictureSide) + 1));
  EXPECT_TRUE(ReadChromePicture(big).isNull());
}

TEST(EgChromeBackfillTest, ChecksThePngHeader) {
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                              0,    0,   0,   13,  'I',  'H',  'D',  'R',
                              0,    0,   0,   64,  0,    0,    0,    64};
  EXPECT_TRUE(IsAcceptablePng(png));
  png[19] = 0;  // width 0
  EXPECT_FALSE(IsAcceptablePng(png));
  png[19] = 64;
  png[22] = 0x10;  // height 4160
  EXPECT_FALSE(IsAcceptablePng(png));
  png[22] = 0;
  png[12] = 'X';  // not IHDR
  EXPECT_FALSE(IsAcceptablePng(png));
  png[12] = 'I';
  png[1] = 'J';  // bad signature
  EXPECT_FALSE(IsAcceptablePng(png));
  png[1] = 'P';
  png.resize(20);  // too short
  EXPECT_FALSE(IsAcceptablePng(png));
}

}  // namespace eg::importer
