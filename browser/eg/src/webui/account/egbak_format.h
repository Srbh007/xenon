// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The .egbak backup file (P4-15): every profile's passwords and Xenon
// settings in one file, encrypted with a passphrase, readable with no server.
// Pure functions with no browser state, so the unit test runs them directly.
//
// File layout (all integers are single bytes):
//   magic "XENONBAK" (8) | version (1) | kdf id (1, 1 = scrypt) |
//   log2 N (1) | r (1) | p (1) | reserved 0 (3) | salt (16) | nonce (24) |
//   XChaCha20-Poly1305 ciphertext of the JSON document, tag last (16)
// The 56-byte header is the AEAD associated data, so a changed header (for
// example weaker scrypt costs) fails to open instead of being trusted.
// Why scrypt, not Argon2id: BoringSSL has scrypt built in and the backup must
// work with no account service at all; the costs (64 MiB) match eg-sync's
// Argon2id memory.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_FORMAT_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_FORMAT_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/time/time.h"
#include "base/types/expected.h"
#include "base/values.h"

namespace eg::backup {

inline constexpr char kFileExtension[] = "egbak";
inline constexpr size_t kMagicBytes = 8;
inline constexpr size_t kSaltBytes = 16;
inline constexpr size_t kNonceBytes = 24;
inline constexpr size_t kTagBytes = 16;
inline constexpr size_t kHeaderBytes = kMagicBytes + 8 + kSaltBytes + kNonceBytes;
inline constexpr uint8_t kFormatVersion = 1;
inline constexpr uint8_t kKdfScrypt = 1;
// scrypt N = 2^16, r = 8, p = 1: 64 MiB, a few tenths of a second.
inline constexpr uint8_t kDefaultLogN = 16;
// Why a range on open: a crafted file must not make the PC spend minutes or
// gigabytes; a weaker file than 2^15 is refused as well.
inline constexpr uint8_t kMinLogN = 15;
inline constexpr uint8_t kMaxLogN = 17;
// The UI asks for at least this many characters (Unicode code points, not
// bytes).
inline constexpr size_t kMinPassphraseChars = 8;
// Why a cap: the file comes from disk through the page; 64 MiB holds far more
// than 50 profiles of passwords.
inline constexpr size_t kMaxFileBytes = 64 * 1024 * 1024;

// True if `passphrase` is valid UTF-8 of at least kMinPassphraseChars code
// points.
bool IsPassphraseLongEnough(std::string_view passphrase);

enum class OpenError {
  kNotEgbak,
  kUnsupportedVersion,
  kTooLarge,
  // Wrong passphrase and a damaged file look the same on purpose (AEAD).
  kWrongPassphraseOrDamaged,
  kBadDocument,
};

// Encrypts `plaintext` with a fresh random salt and nonce. std::nullopt if
// the passphrase is too short or BoringSSL fails. Slow (scrypt): never call
// on the UI thread.
std::optional<std::vector<uint8_t>> Seal(std::string_view plaintext,
                                         std::string_view passphrase);

// Same as Seal() with a fixed salt, nonce and cost, so tests are repeatable.
std::optional<std::vector<uint8_t>> SealWithParamsForTesting(
    std::string_view plaintext,
    std::string_view passphrase,
    base::span<const uint8_t> salt,
    base::span<const uint8_t> nonce,
    uint8_t log_n);

// Decrypts a whole .egbak file. Slow (scrypt): never call on the UI thread.
base::expected<std::string, OpenError> Open(base::span<const uint8_t> file,
                                            std::string_view passphrase);

// ---- The JSON document inside the file -------------------------------------

// One saved password (a subset of password_manager::StoredCredential: the
// fields needed to fill and to show it again).
struct BackupPassword {
  BackupPassword();
  BackupPassword(BackupPassword&&);
  BackupPassword& operator=(BackupPassword&&);
  ~BackupPassword();

  // PasswordForm::Scheme as its integer value (kHtml = 0 ... kUsernameOnly).
  int scheme = 0;
  std::string signon_realm;
  std::string url;
  std::string action;
  std::u16string username_element;
  std::u16string username_value;
  std::u16string password_element;
  std::u16string password_value;
  std::u16string display_name;
  bool blocked_by_user = false;
  base::Time date_created;
};

// One profile: its id, name, Xenon profile prefs and passwords.
struct BackupProfile {
  BackupProfile();
  BackupProfile(BackupProfile&&);
  BackupProfile& operator=(BackupProfile&&);
  ~BackupProfile();

  // Lowercase uuid (EgProfileMeta.eg_profile_id); a restore matches by it.
  std::string eg_profile_id;
  std::u16string name;
  // Pref name -> value, only names from kProfilePrefNames.
  base::DictValue prefs;
  std::vector<BackupPassword> passwords;
};

struct BackupDocument {
  BackupDocument();
  BackupDocument(BackupDocument&&);
  BackupDocument& operator=(BackupDocument&&);
  ~BackupDocument();

  base::Time created_at;
  // Pref name -> value, only names from kLocalStatePrefNames.
  base::DictValue local_state;
  std::vector<BackupProfile> profiles;
};

// The prefs a backup carries (architecture section 6.1). Why an allow list:
// eg.sync.state holds DPAPI-bound secrets that mean nothing on another PC,
// and eg.filters.lists is download state, not a setting.
base::span<const std::string_view> LocalStatePrefNames();
base::span<const std::string_view> ProfilePrefNames();

// JSON text of `doc`. Times are strings of microseconds since the Windows
// epoch, because JSON numbers lose precision past 2^53.
std::string SerializeDocument(const BackupDocument& doc);

// Parses and checks a document; std::nullopt if its frame (format, version,
// profile list) is malformed. Inside it, pref names outside the allow lists,
// pref values that fail egbak_validate.h and logins with a bad url, action or
// realm are dropped, the rest kept. Profile names are capped.
std::optional<BackupDocument> ParseDocument(std::string_view json);

}  // namespace eg::backup

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EGBAK_FORMAT_H_
