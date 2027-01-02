// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/sync/eg_sync_crypto.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <utility>

#include "base/containers/extend.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "crypto/hash.h"
#include "crypto/kdf.h"
#include "crypto/random.h"
#include "crypto/secure_util.h"
#include "third_party/argon2/include/argon2.h"
#include "third_party/boringssl/src/include/openssl/aead.h"

namespace eg::sync {

namespace {

constexpr char kAlgKey[] = "alg";
constexpr char kAlgArgon2id[] = "argon2id";
constexpr char kMemoryKey[] = "m";
constexpr char kPassesKey[] = "t";
constexpr char kLanesKey[] = "p";

// Why these bounds: the floor is our own default (section 4.2: 64 MB, 3
// passes), so a server can't talk the PC down; the ceiling (256 MiB, 8
// passes, 4 lanes) keeps a hostile answer from freezing or exhausting the PC.
constexpr uint32_t kMinMemoryKib = 65536;
constexpr uint32_t kMaxMemoryKib = 256 * 1024;
constexpr uint32_t kMinPasses = 3;
constexpr uint32_t kMaxPasses = 8;
constexpr uint32_t kMinLanes = 1;
constexpr uint32_t kMaxLanes = 4;

// HKDF labels. Why distinct labels: each key has one job, and knowing one
// output tells nothing about the others.
constexpr std::string_view kLoginKeyInfo = "xenon-eg-sync:login-key:v1";
constexpr std::string_view kPassphraseKeyInfo =
    "xenon-eg-sync:passphrase-key:v1";
constexpr std::string_view kRecoveryLoginKeyInfo =
    "xenon-eg-sync:recovery-login-key:v1";
constexpr std::string_view kRecoveryKekInfo = "xenon-eg-sync:recovery-kek:v1";
constexpr std::string_view kKekInfo = "xenon-eg-sync:kek:v1";

constexpr uint8_t kEnvelopeVersion = 1;
constexpr size_t kNonceBytes = 24;
constexpr size_t kTagBytes = 16;

// 256 words, sorted, each with a unique first four letters (checked by the
// unit test), so the byte value is the word's index.
constexpr auto kWords = std::to_array<std::string_view>({
    "acid", "acorn", "actor", "adult", "aisle", "album", "alert", "alley",
    "almond", "amber", "angle", "ankle", "apple", "apron", "arena", "armor",
    "arrow", "artist", "aspen", "atlas", "attic", "autumn", "badge", "bakery",
    "balloon", "bamboo", "banana", "banjo", "barrel", "basket", "beach",
    "beaver", "bell", "bench", "berry", "bicycle", "bison", "blanket",
    "blossom", "bottle", "bracket", "brick", "bridge", "bronze", "brush",
    "bubble", "bucket", "buffalo", "bunny", "button", "cabin", "cactus",
    "camel", "candle", "canoe", "canyon", "carbon", "carpet", "carrot",
    "castle", "cedar", "cello", "cherry", "chess", "chimney", "circle",
    "citrus", "clock", "cloud", "clover", "cobalt", "coconut", "comet",
    "copper", "coral", "cotton", "cousin", "coyote", "crayon", "cricket",
    "crystal", "cube", "curtain", "daisy", "dancer", "delta", "desert",
    "diamond", "dinner", "doctor", "dolphin", "donkey", "dragon", "drum",
    "eagle", "easel", "echo", "eclipse", "elbow", "elephant", "ember", "engine",
    "falcon", "feather", "fence", "fiddle", "finger", "flame", "flute",
    "forest", "fossil", "fountain", "fox", "galaxy", "garden", "garlic",
    "gazelle", "giant", "ginger", "giraffe", "glacier", "globe", "goblet",
    "granite", "grape", "gravel", "guitar", "hammer", "harbor", "harvest",
    "hazel", "helmet", "hermit", "honey", "horizon", "hotel", "iceberg",
    "igloo", "indigo", "island", "ivory", "jacket", "jaguar", "jasmine",
    "jelly", "jewel", "jungle", "kayak", "kernel", "kettle", "kitten", "koala",
    "ladder", "lagoon", "lantern", "lemon", "leopard", "lilac", "lizard",
    "lobster", "locket", "lotus", "magnet", "mango", "maple", "marble",
    "meadow", "melon", "mirror", "monkey", "mosaic", "mountain", "muffin",
    "museum", "napkin", "nectar", "needle", "nickel", "noodle", "oasis",
    "ocean", "olive", "onion", "orange", "orbit", "orchid", "otter", "oyster",
    "paddle", "palace", "panda", "parrot", "peach", "pebble", "pencil",
    "pepper", "piano", "pickle", "pigeon", "pillow", "pirate", "planet", "plum",
    "pocket", "pony", "poppy", "potato", "pumpkin", "puzzle", "quartz", "quill",
    "rabbit", "radish", "raven", "ribbon", "rocket", "saddle", "salmon",
    "sapphire", "scarf", "shovel", "silver", "sketch", "sparrow", "spider",
    "sponge", "squirrel", "stamp", "statue", "sugar", "sunset", "swan",
    "tablet", "tiger", "timber", "tomato", "topaz", "tractor", "tulip",
    "tunnel", "turtle", "umbrella", "valley", "velvet", "violin", "volcano",
    "wagon", "walnut", "walrus", "whale", "whistle", "willow", "window",
    "wizard", "yogurt", "zebra",
});
static_assert(kWords.size() == 256);

std::vector<uint8_t> Hkdf32(base::span<const uint8_t> secret,
                            std::string_view info) {
  std::vector<uint8_t> out(kKeyBytes);
  crypto::kdf::Hkdf(crypto::hash::HashKind::kSha256, secret,
                    base::span<const uint8_t>(), base::as_byte_span(info),
                    out);
  return out;
}

std::array<uint8_t, kRecoveryChecksumBytes> Checksum(
    base::span<const uint8_t> secret) {
  const std::array<uint8_t, crypto::hash::kSha256Size> digest =
      crypto::hash::Sha256(secret);
  std::array<uint8_t, kRecoveryChecksumBytes> out;
  base::span(out).copy_from(
      base::span(digest).first<kRecoveryChecksumBytes>());
  return out;
}

std::optional<uint32_t> FindBounded(const base::DictValue& dict,
                                    const char* key,
                                    uint32_t min,
                                    uint32_t max) {
  std::optional<int> value = dict.FindInt(key);
  if (!value || *value < 0 || static_cast<uint32_t>(*value) < min ||
      static_cast<uint32_t>(*value) > max) {
    return std::nullopt;
  }
  return static_cast<uint32_t>(*value);
}

}  // namespace

base::DictValue DefaultKdfParams() {
  const KdfParams params;
  return base::DictValue()
      .Set(kAlgKey, kAlgArgon2id)
      .Set(kMemoryKey, static_cast<int>(params.memory_kib))
      .Set(kPassesKey, static_cast<int>(params.passes))
      .Set(kLanesKey, static_cast<int>(params.lanes));
}

std::optional<KdfParams> ParseKdfParams(const base::DictValue& params) {
  const std::string* alg = params.FindString(kAlgKey);
  if (!alg || *alg != kAlgArgon2id) {
    return std::nullopt;
  }
  std::optional<uint32_t> memory =
      FindBounded(params, kMemoryKey, kMinMemoryKib, kMaxMemoryKib);
  std::optional<uint32_t> passes =
      FindBounded(params, kPassesKey, kMinPasses, kMaxPasses);
  std::optional<uint32_t> lanes =
      FindBounded(params, kLanesKey, kMinLanes, kMaxLanes);
  if (!memory || !passes || !lanes) {
    return std::nullopt;
  }
  KdfParams out;
  out.memory_kib = *memory;
  out.passes = *passes;
  out.lanes = *lanes;
  return out;
}

std::optional<std::vector<uint8_t>> Argon2id(base::span<const uint8_t> password,
                                             base::span<const uint8_t> salt,
                                             const KdfParams& params,
                                             size_t out_bytes) {
  if (out_bytes == 0 ||
      password.size() > std::numeric_limits<uint32_t>::max() ||
      salt.size() > std::numeric_limits<uint32_t>::max()) {
    return std::nullopt;
  }
  std::vector<uint8_t> out(out_bytes);
  // Why argon2id_hash_raw: single-threaded (the library is built with
  // ARGON2_NO_THREADS), version 0x13, no secret or associated data.
  const int result = argon2id_hash_raw(
      params.passes, params.memory_kib, params.lanes, password.data(),
      password.size(), salt.data(), salt.size(), out.data(), out.size());
  if (result != ARGON2_OK) {
    crypto::SecureZeroBuffer(out);
    return std::nullopt;
  }
  return out;
}

DerivedKeys::DerivedKeys() = default;

DerivedKeys::~DerivedKeys() {
  crypto::SecureZeroBuffer(login_key);
  crypto::SecureZeroBuffer(wrapping_key);
  crypto::SecureZeroBuffer(kek);
}

std::unique_ptr<DerivedKeys> DeriveFromPassphrase(std::string_view passphrase,
                                                  base::span<const uint8_t> salt,
                                                  const KdfParams& params) {
  if (passphrase.empty() || salt.size() != kKdfSaltBytes) {
    return nullptr;
  }
  std::optional<std::vector<uint8_t>> master =
      Argon2id(base::as_byte_span(passphrase), salt, params, kKeyBytes);
  if (!master) {
    return nullptr;
  }
  auto keys = std::make_unique<DerivedKeys>();
  keys->login_key = Hkdf32(*master, kLoginKeyInfo);
  keys->wrapping_key = Hkdf32(*master, kPassphraseKeyInfo);
  crypto::SecureZeroBuffer(*master);
  return keys;
}

std::unique_ptr<DerivedKeys> DeriveFromRecoverySecret(
    base::span<const uint8_t> secret) {
  if (secret.size() != kRecoverySecretBytes) {
    return nullptr;
  }
  auto keys = std::make_unique<DerivedKeys>();
  keys->login_key = Hkdf32(secret, kRecoveryLoginKeyInfo);
  keys->wrapping_key = Hkdf32(secret, kRecoveryKekInfo);
  keys->kek = Hkdf32(secret, kKekInfo);
  return keys;
}

std::vector<uint8_t> WrapKey(base::span<const uint8_t> key,
                             base::span<const uint8_t> plaintext,
                             std::string_view purpose) {
  bssl::ScopedEVP_AEAD_CTX ctx;
  if (key.size() != kKeyBytes ||
      !EVP_AEAD_CTX_init(ctx.get(), EVP_aead_xchacha20_poly1305(), key.data(),
                         key.size(), EVP_AEAD_DEFAULT_TAG_LENGTH, nullptr)) {
    return {};
  }
  std::array<uint8_t, kNonceBytes> nonce;
  crypto::RandBytes(nonce);
  std::vector<uint8_t> sealed(plaintext.size() + kTagBytes);
  size_t sealed_size = 0;
  const base::span<const uint8_t> ad = base::as_byte_span(purpose);
  if (!EVP_AEAD_CTX_seal(ctx.get(), sealed.data(), &sealed_size,
                         sealed.size(), nonce.data(), nonce.size(),
                         plaintext.data(), plaintext.size(), ad.data(),
                         ad.size())) {
    return {};
  }
  sealed.resize(sealed_size);
  std::vector<uint8_t> envelope;
  envelope.reserve(1 + kNonceBytes + sealed.size());
  envelope.push_back(kEnvelopeVersion);
  base::Extend(envelope, base::span<const uint8_t>(nonce));
  base::Extend(envelope, base::span<const uint8_t>(sealed));
  return envelope;
}

std::optional<std::vector<uint8_t>> UnwrapKey(
    base::span<const uint8_t> key,
    base::span<const uint8_t> envelope,
    std::string_view purpose) {
  bssl::ScopedEVP_AEAD_CTX ctx;
  if (key.size() != kKeyBytes || envelope.size() < 1 + kNonceBytes + kTagBytes ||
      envelope[0] != kEnvelopeVersion ||
      !EVP_AEAD_CTX_init(ctx.get(), EVP_aead_xchacha20_poly1305(), key.data(),
                         key.size(), EVP_AEAD_DEFAULT_TAG_LENGTH, nullptr)) {
    return std::nullopt;
  }
  const base::span<const uint8_t> nonce = envelope.subspan(1u, kNonceBytes);
  const base::span<const uint8_t> sealed = envelope.subspan(1u + kNonceBytes);
  const base::span<const uint8_t> ad = base::as_byte_span(purpose);
  std::vector<uint8_t> out(sealed.size());
  size_t out_size = 0;
  if (!EVP_AEAD_CTX_open(ctx.get(), out.data(), &out_size, out.size(),
                         nonce.data(), nonce.size(), sealed.data(),
                         sealed.size(), ad.data(), ad.size())) {
    return std::nullopt;
  }
  out.resize(out_size);
  return out;
}

std::vector<uint8_t> NewRecoverySecret() {
  return crypto::RandBytesAsVector(kRecoverySecretBytes);
}

std::vector<std::string> RecoveryWords(base::span<const uint8_t> secret) {
  if (secret.size() != kRecoverySecretBytes) {
    return {};
  }
  std::vector<std::string> words;
  words.reserve(kRecoveryWordCount);
  for (uint8_t byte : secret) {
    words.emplace_back(kWords[byte]);
  }
  for (uint8_t byte : Checksum(secret)) {
    words.emplace_back(kWords[byte]);
  }
  return words;
}

SecretString::SecretString(std::string value) : value_(std::move(value)) {}

// Why copy-then-wipe rather than a plain move: a short string lives inside
// the object, and a move leaves its bytes behind in the source.
SecretString::SecretString(SecretString&& other) : value_(other.value_) {
  crypto::SecureZeroBuffer(base::as_writable_byte_span(other.value_));
  other.value_.clear();
}

SecretString& SecretString::operator=(SecretString&& other) {
  if (this != &other) {
    crypto::SecureZeroBuffer(base::as_writable_byte_span(value_));
    value_ = other.value_;
    crypto::SecureZeroBuffer(base::as_writable_byte_span(other.value_));
    other.value_.clear();
  }
  return *this;
}

SecretString::~SecretString() {
  crypto::SecureZeroBuffer(base::as_writable_byte_span(value_));
}

bool IsPassphraseLongEnough(std::string_view passphrase) {
  // Counts UTF-8 code points: every byte that is not a continuation byte.
  size_t code_points = 0;
  for (char c : passphrase) {
    if ((static_cast<uint8_t>(c) & 0xC0) != 0x80) {
      ++code_points;
    }
  }
  return code_points >= kMinPassphraseCodePoints;
}

std::optional<std::vector<uint8_t>> ParseRecoveryWords(std::string_view text) {
  const std::vector<std::string_view> parts = base::SplitStringPiece(
      text, " ,\t\r\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  if (parts.size() != kRecoveryWordCount) {
    return std::nullopt;
  }
  std::vector<uint8_t> bytes;
  bytes.reserve(kRecoveryWordCount);
  for (std::string_view part : parts) {
    const std::string word = base::ToLowerASCII(part);
    const auto it = std::ranges::find(kWords, std::string_view(word));
    if (it == kWords.end()) {
      crypto::SecureZeroBuffer(bytes);
      return std::nullopt;
    }
    bytes.push_back(static_cast<uint8_t>(std::distance(kWords.begin(), it)));
  }
  const base::span<const uint8_t> all(bytes);
  const std::array<uint8_t, kRecoveryChecksumBytes> want =
      Checksum(all.first(kRecoverySecretBytes));
  if (!crypto::SecureMemEqual(all.subspan(kRecoverySecretBytes), want)) {
    crypto::SecureZeroBuffer(bytes);
    return std::nullopt;
  }
  bytes.resize(kRecoverySecretBytes);
  return bytes;
}

base::span<const std::string_view> RecoveryWordList() {
  return kWords;
}

}  // namespace eg::sync
