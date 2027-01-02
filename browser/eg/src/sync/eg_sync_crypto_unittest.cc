// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Tests for the EG account crypto (P4-11). Known answers come from RFC 9106
// (the vendored Argon2id itself) and from a second implementation (Go
// golang.org/x/crypto argon2, hkdf and chacha20poly1305, the same library
// family eg-sync uses), so the browser and any other client agree on keys.

#include "chrome/browser/eg/sync/eg_sync_crypto.h"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/argon2/include/argon2.h"

namespace eg::sync {
namespace {

std::vector<uint8_t> Bytes(size_t size, uint8_t value) {
  return std::vector<uint8_t>(size, value);
}

std::vector<uint8_t> Sequence(size_t size, uint8_t first) {
  std::vector<uint8_t> out(size);
  for (size_t i = 0; i < size; ++i) {
    out[i] = static_cast<uint8_t>(first + i);
  }
  return out;
}

std::vector<uint8_t> FromHex(std::string_view hex) {
  std::vector<uint8_t> out;
  EXPECT_TRUE(base::HexStringToBytes(hex, &out));
  return out;
}

// RFC 9106 section 5.3: Argon2id, version 0x13, m=32 KiB, t=3, p=4, with a
// secret and associated data. Proves the vendored library unchanged.
TEST(EgSyncCryptoTest, Rfc9106Argon2idVector) {
  std::vector<uint8_t> password = Bytes(32, 0x01);
  std::vector<uint8_t> salt = Bytes(16, 0x02);
  std::vector<uint8_t> secret = Bytes(8, 0x03);
  std::vector<uint8_t> ad = Bytes(12, 0x04);
  std::array<uint8_t, 32> tag = {};
  argon2_context context = {};
  context.out = tag.data();
  context.outlen = static_cast<uint32_t>(tag.size());
  context.pwd = password.data();
  context.pwdlen = static_cast<uint32_t>(password.size());
  context.salt = salt.data();
  context.saltlen = static_cast<uint32_t>(salt.size());
  context.secret = secret.data();
  context.secretlen = static_cast<uint32_t>(secret.size());
  context.ad = ad.data();
  context.adlen = static_cast<uint32_t>(ad.size());
  context.t_cost = 3;
  context.m_cost = 32;
  context.lanes = 4;
  context.threads = 4;
  context.version = ARGON2_VERSION_13;
  context.flags = ARGON2_DEFAULT_FLAGS;
  ASSERT_EQ(ARGON2_OK, argon2_ctx(&context, Argon2_id));
  EXPECT_EQ(
      "0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659",
      base::HexEncodeLower(tag));
}

// Go: argon2.IDKey("correct horse battery staple", 00..0f, 1, 64, 1, 32)
// and HKDF-SHA256 with our labels.
TEST(EgSyncCryptoTest, PassphraseKeysMatchGo) {
  const std::vector<uint8_t> salt = Sequence(16, 0);
  KdfParams params;
  params.memory_kib = 64;
  params.passes = 1;
  params.lanes = 1;
  const std::string passphrase = "correct horse battery staple";
  std::optional<std::vector<uint8_t>> master =
      Argon2id(base::as_byte_span(passphrase), salt, params, kKeyBytes);
  ASSERT_TRUE(master);
  EXPECT_EQ(
      "92dc5d67019623868bde079275e522f4b7e8213d3414ed85cbc2ac8a41117288",
      base::HexEncodeLower(*master));

  std::unique_ptr<DerivedKeys> keys =
      DeriveFromPassphrase(passphrase, salt, params);
  ASSERT_TRUE(keys);
  EXPECT_EQ(
      "a0203a6c50887dc9a0de82324499e9ed3b4ed1d2c3974b97a7a80efe41c927dc",
      base::HexEncodeLower(keys->login_key));
  EXPECT_EQ(
      "df1c6f1f504143897e8f85d47dca6e88f899b5a7b03d3840a267c9c1768d31d0",
      base::HexEncodeLower(keys->wrapping_key));
  EXPECT_TRUE(keys->kek.empty());
}

TEST(EgSyncCryptoTest, PassphraseNeedsSaltAndText) {
  EXPECT_FALSE(DeriveFromPassphrase("", Sequence(16, 0), KdfParams()));
  EXPECT_FALSE(DeriveFromPassphrase("x", Sequence(15, 0), KdfParams()));
}

TEST(EgSyncCryptoTest, RecoveryKeysMatchGo) {
  std::unique_ptr<DerivedKeys> keys =
      DeriveFromRecoverySecret(Sequence(kRecoverySecretBytes, 1));
  ASSERT_TRUE(keys);
  EXPECT_EQ(
      "a01541ab741f0b2a9dced1bfd35e694a4ea884d4ace3b8519e4bbf3cfeb37e68",
      base::HexEncodeLower(keys->login_key));
  EXPECT_EQ(
      "c3fa33006864f6969a036f1baa9fb5bdccf2d16f02fcaee463ba6a120a7b5ace",
      base::HexEncodeLower(keys->wrapping_key));
  EXPECT_EQ(
      "eeacfa964442bc5543bbaa3cde9e711ec2a678632a5772c00f07425f5d671243",
      base::HexEncodeLower(keys->kek));
  EXPECT_FALSE(DeriveFromRecoverySecret(Sequence(21, 1)));
}

// Go: chacha20poly1305.NewX(11*32).Seal(nonce 22*24, 33*32, ad).
TEST(EgSyncCryptoTest, OpensGoEnvelope) {
  const std::string purpose = std::string(kVaultKeyPurposePrefix) +
                              "0f0e0d0c-0b0a-4908-8706-050403020100";
  const std::vector<uint8_t> envelope = FromHex(
      "01222222222222222222222222222222222222222222222222b054d43f6f8ad7a7d67e"
      "27f88e4a92d101a4f0e726adc9d7537845d442d36a168b12ac635bd27b7ec83fe1e039"
      "b55d10");
  std::optional<std::vector<uint8_t>> opened =
      UnwrapKey(Bytes(32, 0x11), envelope, purpose);
  ASSERT_TRUE(opened);
  EXPECT_EQ(Bytes(32, 0x33), *opened);
  // Bound to the vault: another uuid can't open it.
  EXPECT_FALSE(UnwrapKey(Bytes(32, 0x11), envelope,
                         std::string(kVaultKeyPurposePrefix) + "other"));
}

TEST(EgSyncCryptoTest, WrapRoundTripAndTamper) {
  const std::vector<uint8_t> key = Bytes(32, 0x42);
  const std::vector<uint8_t> secret = Bytes(32, 0x07);
  std::vector<uint8_t> envelope = WrapKey(key, secret, kKekPurpose);
  ASSERT_EQ(1u + 24u + 32u + 16u, envelope.size());
  EXPECT_EQ(secret, UnwrapKey(key, envelope, kKekPurpose));
  // Fresh nonce every time.
  EXPECT_NE(envelope, WrapKey(key, secret, kKekPurpose));
  // Wrong key, wrong purpose, flipped byte, bad version, short input.
  EXPECT_FALSE(UnwrapKey(Bytes(32, 0x43), envelope, kKekPurpose));
  EXPECT_FALSE(UnwrapKey(key, envelope, kVaultKeyPurposePrefix));
  std::vector<uint8_t> flipped = envelope;
  flipped.back() ^= 1;
  EXPECT_FALSE(UnwrapKey(key, flipped, kKekPurpose));
  std::vector<uint8_t> version = envelope;
  version[0] = 2;
  EXPECT_FALSE(UnwrapKey(key, version, kKekPurpose));
  EXPECT_FALSE(UnwrapKey(key, Bytes(20, 1), kKekPurpose));
  EXPECT_TRUE(WrapKey(Bytes(16, 1), secret, kKekPurpose).empty());
}

TEST(EgSyncCryptoTest, WordListIsUnambiguous) {
  base::span<const std::string_view> words = RecoveryWordList();
  ASSERT_EQ(256u, words.size());
  std::set<std::string_view> prefixes;
  for (std::string_view word : words) {
    EXPECT_GE(word.size(), 3u);
    EXPECT_EQ(std::string(word), base::ToLowerASCII(word));
    prefixes.insert(word.substr(0, 4));
  }
  EXPECT_EQ(256u, prefixes.size());
}

TEST(EgSyncCryptoTest, RecoveryWordsRoundTrip) {
  const std::vector<uint8_t> secret = Sequence(kRecoverySecretBytes, 1);
  std::vector<std::string> words = RecoveryWords(secret);
  ASSERT_EQ(kRecoveryWordCount, words.size());
  // Go: sha256(01..16)[:2] = 01 26 -> the checksum words.
  EXPECT_EQ(std::string(RecoveryWordList()[0x01]), words[22]);
  EXPECT_EQ(std::string(RecoveryWordList()[0x26]), words[23]);

  std::string text = base::JoinString(words, " ");
  EXPECT_EQ(secret, ParseRecoveryWords(text));
  // Any case, commas and new lines.
  EXPECT_EQ(secret,
            ParseRecoveryWords(base::ToUpperASCII(
                base::JoinString(words, ",\n"))));

  // A swapped word fails the checksum; a wrong count or word fails too.
  std::vector<std::string> swapped = words;
  std::swap(swapped[0], swapped[1]);
  EXPECT_FALSE(ParseRecoveryWords(base::JoinString(swapped, " ")));
  words.pop_back();
  EXPECT_FALSE(ParseRecoveryWords(base::JoinString(words, " ")));
  words.push_back("notaword");
  EXPECT_FALSE(ParseRecoveryWords(base::JoinString(words, " ")));
}

TEST(EgSyncCryptoTest, KdfParamsRejectDowngrade) {
  std::optional<KdfParams> params = ParseKdfParams(DefaultKdfParams());
  ASSERT_TRUE(params);
  EXPECT_EQ(65536u, params->memory_kib);
  EXPECT_EQ(3u, params->passes);
  EXPECT_EQ(1u, params->lanes);

  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("m", 1024)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("t", 1)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("p", 0)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("m", 1 << 30)));
  EXPECT_TRUE(ParseKdfParams(DefaultKdfParams().Set("m", 262144)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("m", 262145)));
  EXPECT_TRUE(ParseKdfParams(DefaultKdfParams().Set("t", 8)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("t", 9)));
  EXPECT_FALSE(ParseKdfParams(DefaultKdfParams().Set("alg", "argon2i")));
  EXPECT_FALSE(ParseKdfParams(base::DictValue()));
}

TEST(EgSyncCryptoTest, PassphraseMinimumCountsCodePoints) {
  EXPECT_FALSE(IsPassphraseLongEnough("elevenchars"));
  EXPECT_TRUE(IsPassphraseLongEnough("twelve chars"));
  // 11 two-byte letters: 22 bytes but only 11 code points.
  EXPECT_FALSE(IsPassphraseLongEnough(
      "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
      "\xc3\xa9\xc3\xa9\xc3\xa9"));
}

}  // namespace
}  // namespace eg::sync
