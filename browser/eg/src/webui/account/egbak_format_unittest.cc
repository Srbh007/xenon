// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the .egbak file (P4-15): round trip, wrong passphrase, a changed
// byte anywhere, a weakened header, and the document checks.

#include "chrome/browser/eg/webui/account/egbak_format.h"
#include "chrome/browser/eg/webui/account/egbak_validate.h"

#include <array>
#include <string>
#include <vector>

#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace eg::backup {
namespace {

constexpr char kPassphrase[] = "correct horse battery";
constexpr char kProfileUuid[] = "0f8fad5b-d9cb-469f-a165-70867728950e";

std::vector<uint8_t> SealFixed(std::string_view text) {
  std::array<uint8_t, kSaltBytes> salt;
  salt.fill(7);
  std::array<uint8_t, kNonceBytes> nonce;
  nonce.fill(9);
  // Why 2^15: the smallest cost Open() accepts keeps the test fast.
  return SealWithParamsForTesting(text, kPassphrase, salt, nonce, kMinLogN)
      .value();
}

TEST(EgbakFormatTest, RoundTrip) {
  std::vector<uint8_t> file = SealFixed("hello backup");
  ASSERT_EQ(file.size(), kHeaderBytes + 12 + kTagBytes);
  auto opened = Open(file, kPassphrase);
  ASSERT_TRUE(opened.has_value());
  EXPECT_EQ(*opened, "hello backup");
}

TEST(EgbakFormatTest, WrongPassphraseFails) {
  std::vector<uint8_t> file = SealFixed("secret");
  auto opened = Open(file, "not the passphrase");
  ASSERT_FALSE(opened.has_value());
  EXPECT_EQ(opened.error(), OpenError::kWrongPassphraseOrDamaged);
}

TEST(EgbakFormatTest, AnyChangedByteFails) {
  const std::vector<uint8_t> file = SealFixed("secret");
  // Salt, nonce, ciphertext and tag (the magic and cost bytes have their own
  // errors below).
  for (size_t i = kMagicBytes + 8; i < file.size(); ++i) {
    std::vector<uint8_t> bad = file;
    bad[i] ^= 1;
    EXPECT_FALSE(Open(bad, kPassphrase).has_value()) << "byte " << i;
  }
}

TEST(EgbakFormatTest, HeaderChecks) {
  std::vector<uint8_t> file = SealFixed("secret");
  std::vector<uint8_t> bad_magic = file;
  bad_magic[0] = 'Y';
  EXPECT_EQ(Open(bad_magic, kPassphrase).error(), OpenError::kNotEgbak);

  std::vector<uint8_t> weak = file;
  weak[kMagicBytes + 2] = kMinLogN - 1;
  EXPECT_EQ(Open(weak, kPassphrase).error(), OpenError::kUnsupportedVersion);

  std::vector<uint8_t> version = file;
  version[kMagicBytes] = kFormatVersion + 1;
  EXPECT_EQ(Open(version, kPassphrase).error(),
            OpenError::kUnsupportedVersion);

  std::vector<uint8_t> tiny(kHeaderBytes, 0);
  EXPECT_EQ(Open(tiny, kPassphrase).error(), OpenError::kNotEgbak);
}

TEST(EgbakFormatTest, ShortPassphraseRefused) {
  std::array<uint8_t, kSaltBytes> salt{};
  std::array<uint8_t, kNonceBytes> nonce{};
  EXPECT_FALSE(
      SealWithParamsForTesting("x", "short", salt, nonce, kMinLogN).has_value());
}

TEST(EgbakFormatTest, PassphraseMinimumCountsCharacters) {
  // Five two-byte characters: 10 bytes, still too short.
  EXPECT_FALSE(IsPassphraseLongEnough("\u00e4\u00e4\u00e4\u00e4\u00e4"));
  EXPECT_TRUE(IsPassphraseLongEnough(
      "\u00e4\u00e4\u00e4\u00e4\u00e4\u00e4\u00e4\u00e4"));
  EXPECT_FALSE(IsPassphraseLongEnough("\xff\xff\xff\xff\xff\xff\xff\xff"));
}

TEST(EgbakFormatTest, BadLoginsAndPrefValuesAreDropped) {
  BackupDocument doc;
  doc.local_state.Set("eg.theme.mode", "neon");
  doc.local_state.Set("eg.theme.font_scale", 500);
  doc.local_state.Set("eg.update.channel", "beta");
  BackupProfile profile;
  profile.eg_profile_id = kProfileUuid;
  profile.name = std::u16string(300, u'a');
  profile.prefs.Set("eg.theme.accent", "red");
  auto add = [&](const char* realm, const char* url, const char* action) {
    BackupPassword pw;
    pw.signon_realm = realm;
    pw.url = url;
    pw.action = action;
    pw.password_value = u"secret";
    profile.passwords.push_back(std::move(pw));
  };
  add("https://a.xenon.test/", "https://a.xenon.test/login", "");
  add("https://b.xenon.test/", "https://a.xenon.test/login", "");
  add("javascript:x", "javascript:alert(1)", "");
  add("https://a.xenon.test/", "https://a.xenon.test/", "file:///c/x");
  add("android://aGFzaA==@test.xenon.app/", "", "");
  add("android://aGFzaA==@test.xenon.app/", "https://a.xenon.test/", "");
  doc.profiles.push_back(std::move(profile));

  std::optional<BackupDocument> back = ParseDocument(SerializeDocument(doc));
  ASSERT_TRUE(back.has_value());
  EXPECT_FALSE(back->local_state.Find("eg.theme.mode"));
  EXPECT_FALSE(back->local_state.Find("eg.theme.font_scale"));
  EXPECT_EQ(*back->local_state.FindString("eg.update.channel"), "beta");
  ASSERT_EQ(back->profiles.size(), 1u);
  EXPECT_EQ(back->profiles[0].name.size(), kMaxProfileNameChars);
  EXPECT_FALSE(back->profiles[0].prefs.Find("eg.theme.accent"));
  ASSERT_EQ(back->profiles[0].passwords.size(), 2u);
  EXPECT_EQ(back->profiles[0].passwords[0].url,
            "https://a.xenon.test/login");
  EXPECT_EQ(back->profiles[0].passwords[1].signon_realm,
            "android://aGFzaA==@test.xenon.app/");
}

TEST(EgbakFormatTest, DocumentRoundTripKeepsOnlyAllowedPrefs) {
  BackupDocument doc;
  doc.created_at = base::Time::FromDeltaSinceWindowsEpoch(
      base::Microseconds(13350000000123456));
  doc.local_state.Set("eg.theme.mode", "dark");
  doc.local_state.Set("eg.sync.state", "must not be saved");
  BackupProfile profile;
  profile.eg_profile_id = kProfileUuid;
  profile.name = u"Work";
  profile.prefs.Set("eg.shields.enabled", false);
  profile.prefs.Set("some.other.pref", 1);
  BackupPassword pw;
  pw.signon_realm = "https://login.xenon.test/";
  pw.url = "https://login.xenon.test/";
  pw.username_value = u"owner";
  pw.password_value = u"p\u00e4ss";
  pw.date_created = doc.created_at;
  profile.passwords.push_back(std::move(pw));
  doc.profiles.push_back(std::move(profile));

  std::optional<BackupDocument> back =
      ParseDocument(SerializeDocument(doc));
  ASSERT_TRUE(back.has_value());
  EXPECT_EQ(back->created_at, doc.created_at);
  EXPECT_EQ(*back->local_state.FindString("eg.theme.mode"), "dark");
  EXPECT_FALSE(back->local_state.Find("eg.sync.state"));
  ASSERT_EQ(back->profiles.size(), 1u);
  EXPECT_EQ(back->profiles[0].eg_profile_id, kProfileUuid);
  EXPECT_EQ(back->profiles[0].name, u"Work");
  EXPECT_EQ(back->profiles[0].prefs.FindBool("eg.shields.enabled"), false);
  EXPECT_FALSE(back->profiles[0].prefs.Find("some.other.pref"));
  ASSERT_EQ(back->profiles[0].passwords.size(), 1u);
  EXPECT_EQ(back->profiles[0].passwords[0].password_value, u"p\u00e4ss");
  EXPECT_EQ(back->profiles[0].passwords[0].date_created, doc.created_at);
}

TEST(EgbakFormatTest, BadDocumentsRefused) {
  EXPECT_FALSE(ParseDocument("not json").has_value());
  EXPECT_FALSE(ParseDocument("{}").has_value());
  // A profile id that is not a lowercase uuid.
  EXPECT_FALSE(ParseDocument(R"({"format":"xenon-egbak","version":1,
      "created_at":"0","local_state":{},"profiles":[{"eg_profile_id":"X",
      "name":"a","prefs":{},"passwords":[]}]})")
                   .has_value());
  EXPECT_TRUE(ParseDocument(R"({"format":"xenon-egbak","version":1,
      "created_at":"0","local_state":{},"profiles":[]})")
                  .has_value());
}

}  // namespace
}  // namespace eg::backup
