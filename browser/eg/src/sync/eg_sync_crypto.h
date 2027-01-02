// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon EG account crypto (P4-11, architecture section 4.2 "Crypto"). Pure
// functions with no browser state, so the unit test runs them directly:
//  - passphrase -> Argon2id (third_party/argon2) -> master key -> HKDF-SHA256
//    -> login_key (sent, hashed again by eg-sync) + passphrase_key (never
//    leaves the PC);
//  - key wrapping with XChaCha20-Poly1305 (BoringSSL), the purpose bound as
//    associated data so a wrapped KEK can't be passed off as a vault key;
//  - the 24-word recovery key. The words carry a 176-bit secret (+16-bit
//    checksum); the KEK and recovery_login_key are both HKDF outputs of it.
//    Why derived, not a random KEK wrapped by it: eg-sync's recover route
//    never returns recovery_wrapped_data_key, so on a new PC the words alone
//    must give the KEK back.

#ifndef CHROME_BROWSER_EG_SYNC_EG_SYNC_CRYPTO_H_
#define CHROME_BROWSER_EG_SYNC_EG_SYNC_CRYPTO_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/values.h"

namespace eg::sync {

inline constexpr size_t kKeyBytes = 32;
// eg-sync's auth.KDFSaltLen.
inline constexpr size_t kKdfSaltBytes = 16;
inline constexpr size_t kRecoveryWordCount = 24;
inline constexpr size_t kRecoverySecretBytes = 22;
inline constexpr size_t kRecoveryChecksumBytes = 2;
static_assert(kRecoverySecretBytes + kRecoveryChecksumBytes ==
              kRecoveryWordCount);

// Associated-data labels for WrapKey()/UnwrapKey().
inline constexpr char kKekPurpose[] = "xenon-eg-sync:kek:v1";
// Followed by the vault uuid.
inline constexpr char kVaultKeyPurposePrefix[] = "xenon-eg-sync:vault-key:v1:";
// Followed by the vault uuid. Vault names are sealed with the KEK so the
// server never sees profile names.
inline constexpr char kVaultNamePurposePrefix[] =
    "xenon-eg-sync:vault-name:v1:";

// The shortest passphrase the PC accepts when one is set (register, change,
// recover), in Unicode code points.
inline constexpr size_t kMinPassphraseCodePoints = 12;
bool IsPassphraseLongEnough(std::string_view passphrase);

// A passphrase copy that is wiped when it goes away, also when a callback
// holding it is dropped without running (shutdown, a canceled call).
class SecretString {
 public:
  explicit SecretString(std::string value);
  SecretString(SecretString&& other);
  SecretString& operator=(SecretString&& other);
  SecretString(const SecretString&) = delete;
  SecretString& operator=(const SecretString&) = delete;
  ~SecretString();

  const std::string& get() const { return value_; }
  bool empty() const { return value_.empty(); }

 private:
  std::string value_;
};

// Argon2id cost. Memory is in KiB, as in kdf_params "m".
struct KdfParams {
  uint32_t memory_kib = 65536;
  uint32_t passes = 3;
  uint32_t lanes = 1;
};

// {"alg":"argon2id","m":65536,"t":3,"p":1}: eg-sync's DefaultKDFParams, so
// real accounts look like unknown emails at prelogin.
base::DictValue DefaultKdfParams();

// Reads kdf_params from prelogin. Why bounds: a hostile server must not make
// the PC derive with weak params (downgrade) or exhaust its memory.
std::optional<KdfParams> ParseKdfParams(const base::DictValue& params);

// Raw Argon2id (RFC 9106, version 0x13) of `out_bytes` bytes. Slow on
// purpose (about 64 MB, tenths of a second): never call on the UI thread.
std::optional<std::vector<uint8_t>> Argon2id(base::span<const uint8_t> password,
                                             base::span<const uint8_t> salt,
                                             const KdfParams& params,
                                             size_t out_bytes);

// The two keys split from one secret. Zeroed when destroyed.
struct DerivedKeys {
  DerivedKeys();
  DerivedKeys(const DerivedKeys&) = delete;
  DerivedKeys& operator=(const DerivedKeys&) = delete;
  ~DerivedKeys();

  // Sent to eg-sync (login_key, or recovery_login_key).
  std::vector<uint8_t> login_key;
  // Stays on the PC: wraps the KEK (passphrase_key, or recovery_kek).
  std::vector<uint8_t> wrapping_key;
  // Only for recovery-derived keys: the account KEK itself.
  std::vector<uint8_t> kek;
};

// Passphrase -> Argon2id -> HKDF split. Empty result on failure.
std::unique_ptr<DerivedKeys> DeriveFromPassphrase(std::string_view passphrase,
                                                  base::span<const uint8_t> salt,
                                                  const KdfParams& params);
// Recovery secret -> kek, recovery_login_key, recovery_kek (HKDF only; the
// secret already has 176 random bits).
std::unique_ptr<DerivedKeys> DeriveFromRecoverySecret(
    base::span<const uint8_t> secret);

// 0x01 || 24-byte random nonce || XChaCha20-Poly1305(key, plaintext, ad =
// purpose). Empty on failure.
std::vector<uint8_t> WrapKey(base::span<const uint8_t> key,
                             base::span<const uint8_t> plaintext,
                             std::string_view purpose);
std::optional<std::vector<uint8_t>> UnwrapKey(
    base::span<const uint8_t> key,
    base::span<const uint8_t> envelope,
    std::string_view purpose);

// A fresh random recovery secret.
std::vector<uint8_t> NewRecoverySecret();
// The 24 words for `secret` (kRecoverySecretBytes bytes).
std::vector<std::string> RecoveryWords(base::span<const uint8_t> secret);
// Reads words separated by spaces, commas or new lines, any case. Nothing
// when a word is unknown, the count is wrong or the checksum fails.
std::optional<std::vector<uint8_t>> ParseRecoveryWords(std::string_view text);

// The word list: 256 words, each with a unique 4-letter start.
base::span<const std::string_view> RecoveryWordList();

}  // namespace eg::sync

#endif  // CHROME_BROWSER_EG_SYNC_EG_SYNC_CRYPTO_H_
