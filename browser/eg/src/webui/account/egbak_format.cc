// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/egbak_format.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/containers/span.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/webui/account/egbak_validate.h"
#include "third_party/boringssl/src/include/openssl/aead.h"
#include "third_party/boringssl/src/include/openssl/evp.h"
#include "third_party/boringssl/src/include/openssl/mem.h"
#include "third_party/boringssl/src/include/openssl/rand.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace eg::backup {

namespace {

constexpr std::array<uint8_t, kMagicBytes> kMagic = {'X', 'E', 'N', 'O',
                                                     'N', 'B', 'A', 'K'};
constexpr uint8_t kScryptR = 8;
constexpr uint8_t kScryptP = 1;
constexpr size_t kKeyBytes = 32;
// Header offsets.
constexpr size_t kVersionAt = kMagicBytes;
constexpr size_t kKdfAt = kVersionAt + 1;
constexpr size_t kLogNAt = kKdfAt + 1;
constexpr size_t kRAt = kLogNAt + 1;
constexpr size_t kPAt = kRAt + 1;
constexpr size_t kSaltAt = kPAt + 1 + 3;
constexpr size_t kNonceAt = kSaltAt + kSaltBytes;
static_assert(kNonceAt + kNonceBytes == kHeaderBytes);

// Document keys and limits.
constexpr char kDocFormat[] = "format";
constexpr char kDocFormatValue[] = "xenon-egbak";
constexpr char kDocVersion[] = "version";
constexpr char kDocCreatedAt[] = "created_at";
constexpr char kDocLocalState[] = "local_state";
constexpr char kDocProfiles[] = "profiles";
constexpr char kProfileId[] = "eg_profile_id";
constexpr char kProfileName[] = "name";
constexpr char kProfilePrefs[] = "prefs";
constexpr char kProfilePasswords[] = "passwords";
constexpr char kPwScheme[] = "scheme";
constexpr char kPwSignonRealm[] = "signon_realm";
constexpr char kPwUrl[] = "url";
constexpr char kPwAction[] = "action";
constexpr char kPwUsernameElement[] = "username_element";
constexpr char kPwUsernameValue[] = "username_value";
constexpr char kPwPasswordElement[] = "password_element";
constexpr char kPwPasswordValue[] = "password_value";
constexpr char kPwDisplayName[] = "display_name";
constexpr char kPwBlocked[] = "blocked_by_user";
constexpr char kPwDateCreated[] = "date_created";
// Why: more profiles than the 64 vaults eg-sync allows means a crafted file.
constexpr size_t kMaxProfiles = 64;
constexpr size_t kMaxPasswordsPerProfile = 100000;
// PasswordForm::Scheme::kMaxValue (kUsernameOnly).
constexpr int kMaxScheme = 4;

constexpr std::string_view kLocalStatePrefs[] = {
    eg::pref_names::kProfiles,
    eg::pref_names::kLinkRules,
    eg::pref_names::kThemeMode,
    eg::pref_names::kThemeDensity,
    eg::pref_names::kThemeRadius,
    eg::pref_names::kThemeFontScale,
    eg::pref_names::kMemoryBudgetMb,
    eg::pref_names::kMemoryBudgetEnabled,
    eg::pref_names::kMemoryIdleSleepMin,
    eg::pref_names::kMemoryBatterySleepMin,
    eg::pref_names::kMemoryHoverWakeMs,
    eg::pref_names::kMemoryNeverSleepPinned,
    eg::pref_names::kMemoryProfileCacheMb,
    eg::pref_names::kMemoryTotalCacheMb,
    eg::pref_names::kFilterUpdateHours,
    eg::pref_names::kUpdateChannel,
};

constexpr std::string_view kProfilePrefNames[] = {
    eg::pref_names::kShieldsEnabled,   eg::pref_names::kShieldsSites,
    eg::pref_names::kShieldsCleanLinks, eg::pref_names::kThemeAccent,
    eg::pref_names::kToolbarButtons,   eg::pref_names::kSyncEnabledTypes,
};

// scrypt(passphrase, salt) -> 32-byte key. Why max_mem with headroom:
// BoringSSL needs 128 * r * N bytes plus a little; its default cap is 65 MiB,
// just under what N = 2^16 needs.
std::optional<std::array<uint8_t, kKeyBytes>> DeriveKey(
    std::string_view passphrase,
    base::span<const uint8_t> salt,
    uint8_t log_n) {
  const uint64_t n = uint64_t{1} << log_n;
  const size_t max_mem = static_cast<size_t>(128 * kScryptR * n) +
                         (16u * 1024 * 1024);
  std::array<uint8_t, kKeyBytes> key;
  if (EVP_PBE_scrypt(passphrase.data(), passphrase.size(), salt.data(),
                     salt.size(), n, kScryptR, kScryptP, max_mem, key.data(),
                     key.size()) != 1) {
    return std::nullopt;
  }
  return key;
}

std::string TimeToString(base::Time time) {
  return base::NumberToString(
      time.ToDeltaSinceWindowsEpoch().InMicroseconds());
}

std::optional<base::Time> TimeFromString(const std::string* text) {
  int64_t micros = 0;
  if (!text || !base::StringToInt64(*text, &micros) || micros < 0) {
    return std::nullopt;
  }
  return base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(micros));
}

using CleanFn = std::optional<base::Value> (*)(std::string_view,
                                              const base::Value&);

// Copies only allowed names out of `in`, each value checked and cleaned by
// `clean` (egbak_validate.h); a value that fails is left out.
base::DictValue FilterPrefs(const base::DictValue& in,
                            base::span<const std::string_view> allowed,
                            CleanFn clean) {
  base::DictValue out;
  for (std::string_view name : allowed) {
    if (const base::Value* value = in.Find(name)) {
      if (std::optional<base::Value> cleaned = clean(name, *value)) {
        out.Set(name, std::move(*cleaned));
      }
    }
  }
  return out;
}

// signon_realm of a login saved by an Android app (android://hash@package/).
constexpr std::string_view kAndroidRealmPrefix = "android://";

// A saved login's url or action: empty, or a valid http(s) URL.
bool IsLoginUrl(const GURL& url) {
  return url.is_valid() &&
         (url.SchemeIs(url::kHttpsScheme) || url.SchemeIs(url::kHttpScheme));
}

// signon_realm must name the same site as url, as the password manager
// writes it: "https://host[:port]/" for HTML forms, that plus a realm for
// HTTP auth (schemes 1..3). Why: a realm of another site would let a
// crafted file plant a password the browser offers on that site.
bool RealmMatchesUrl(const std::string& realm, const GURL& url, int scheme) {
  const std::string origin = url.DeprecatedGetOriginAsURL().spec();
  if (scheme == 0 || scheme == 4) {  // kHtml, kUsernameOnly.
    return realm == origin;
  }
  return realm.starts_with(origin);
}

std::optional<std::u16string> FindString16(const base::DictValue& dict,
                                           std::string_view key) {
  const std::string* text = dict.FindString(key);
  if (!text) {
    return std::nullopt;
  }
  return base::UTF8ToUTF16(*text);
}

std::optional<BackupPassword> ParsePassword(const base::DictValue& dict) {
  BackupPassword pw;
  std::optional<int> scheme = dict.FindInt(kPwScheme);
  const std::string* realm = dict.FindString(kPwSignonRealm);
  const std::string* url = dict.FindString(kPwUrl);
  const std::string* action = dict.FindString(kPwAction);
  std::optional<std::u16string> username_element =
      FindString16(dict, kPwUsernameElement);
  std::optional<std::u16string> username_value =
      FindString16(dict, kPwUsernameValue);
  std::optional<std::u16string> password_element =
      FindString16(dict, kPwPasswordElement);
  std::optional<std::u16string> password_value =
      FindString16(dict, kPwPasswordValue);
  std::optional<std::u16string> display_name =
      FindString16(dict, kPwDisplayName);
  std::optional<bool> blocked = dict.FindBool(kPwBlocked);
  std::optional<base::Time> created =
      TimeFromString(dict.FindString(kPwDateCreated));
  if (!scheme || *scheme < 0 || *scheme > kMaxScheme || !realm ||
      realm->empty() || !url || !action || !username_element ||
      !username_value || !password_element || !password_value ||
      !display_name || !blocked || !created) {
    return std::nullopt;
  }
  const GURL parsed_url(*url);
  const GURL parsed_action(*action);
  if (realm->starts_with(kAndroidRealmPrefix)) {
    // An Android app login: kept as saved, with no url or the realm's own.
    if (!url->empty() && *url != *realm && parsed_url.spec() != *realm) {
      return std::nullopt;
    }
  } else if (!IsLoginUrl(parsed_url) ||
             (!action->empty() && !IsLoginUrl(parsed_action)) ||
             !RealmMatchesUrl(*realm, parsed_url, *scheme)) {
    return std::nullopt;
  }
  pw.scheme = *scheme;
  pw.signon_realm = *realm;
  pw.url = *url;
  pw.action = *action;
  pw.username_element = std::move(*username_element);
  pw.username_value = std::move(*username_value);
  pw.password_element = std::move(*password_element);
  pw.password_value = std::move(*password_value);
  pw.display_name = std::move(*display_name);
  pw.blocked_by_user = *blocked;
  pw.date_created = *created;
  return pw;
}

}  // namespace

BackupPassword::BackupPassword() = default;
BackupPassword::BackupPassword(BackupPassword&&) = default;
BackupPassword& BackupPassword::operator=(BackupPassword&&) = default;
// Why: the password must not linger in freed memory longer than needed.
BackupPassword::~BackupPassword() {
  std::fill(password_value.begin(), password_value.end(), u'\0');
}

BackupProfile::BackupProfile() = default;
BackupProfile::BackupProfile(BackupProfile&&) = default;
BackupProfile& BackupProfile::operator=(BackupProfile&&) = default;
BackupProfile::~BackupProfile() = default;

BackupDocument::BackupDocument() = default;
BackupDocument::BackupDocument(BackupDocument&&) = default;
BackupDocument& BackupDocument::operator=(BackupDocument&&) = default;
BackupDocument::~BackupDocument() = default;

base::span<const std::string_view> LocalStatePrefNames() {
  return kLocalStatePrefs;
}

base::span<const std::string_view> ProfilePrefNames() {
  return kProfilePrefNames;
}

bool IsPassphraseLongEnough(std::string_view passphrase) {
  std::optional<size_t> chars =
      base::CountUnicodeCharacters(passphrase, kMinPassphraseChars);
  return chars && *chars >= kMinPassphraseChars;
}

namespace {

// The one sealing path; Seal() and the test hook only pick the salt, nonce
// and cost.
std::optional<std::vector<uint8_t>> SealWithParams(
    std::string_view plaintext,
    std::string_view passphrase,
    base::span<const uint8_t> salt,
    base::span<const uint8_t> nonce,
    uint8_t log_n) {
  if (!IsPassphraseLongEnough(passphrase) || salt.size() != kSaltBytes ||
      nonce.size() != kNonceBytes || log_n < kMinLogN || log_n > kMaxLogN) {
    return std::nullopt;
  }
  std::optional<std::array<uint8_t, kKeyBytes>> key =
      DeriveKey(passphrase, salt, log_n);
  if (!key) {
    return std::nullopt;
  }

  std::vector<uint8_t> out(kHeaderBytes + plaintext.size() + kTagBytes);
  std::copy(kMagic.begin(), kMagic.end(), out.begin());
  out[kVersionAt] = kFormatVersion;
  out[kKdfAt] = kKdfScrypt;
  out[kLogNAt] = log_n;
  out[kRAt] = kScryptR;
  out[kPAt] = kScryptP;
  std::copy(salt.begin(), salt.end(), out.begin() + kSaltAt);
  std::copy(nonce.begin(), nonce.end(), out.begin() + kNonceAt);

  // The header (with the nonce in it) is the associated data; the sealed
  // text and tag follow it.
  const base::span<uint8_t> all(out);
  const base::span<uint8_t> sealed = all.subspan(kHeaderBytes);
  const base::span<const uint8_t> header = all.first(kHeaderBytes);
  const base::span<const uint8_t> nonce_in =
      all.subspan(kNonceAt, kNonceBytes);
  const base::span<const uint8_t> plain = base::as_byte_span(plaintext);
  bssl::ScopedEVP_AEAD_CTX ctx;
  size_t written = 0;
  const bool ok =
      EVP_AEAD_CTX_init(ctx.get(), EVP_aead_xchacha20_poly1305(), key->data(),
                        key->size(), EVP_AEAD_DEFAULT_TAG_LENGTH,
                        nullptr) == 1 &&
      EVP_AEAD_CTX_seal(ctx.get(), sealed.data(), &written, sealed.size(),
                        nonce_in.data(), nonce_in.size(), plain.data(),
                        plain.size(), header.data(), header.size()) == 1;
  OPENSSL_cleanse(key->data(), key->size());
  if (!ok || written != plaintext.size() + kTagBytes) {
    return std::nullopt;
  }
  return out;
}

}  // namespace

std::optional<std::vector<uint8_t>> SealWithParamsForTesting(
    std::string_view plaintext,
    std::string_view passphrase,
    base::span<const uint8_t> salt,
    base::span<const uint8_t> nonce,
    uint8_t log_n) {
  return SealWithParams(plaintext, passphrase, salt, nonce, log_n);
}

std::optional<std::vector<uint8_t>> Seal(std::string_view plaintext,
                                         std::string_view passphrase) {
  std::array<uint8_t, kSaltBytes> salt;
  std::array<uint8_t, kNonceBytes> nonce;
  if (RAND_bytes(salt.data(), salt.size()) != 1 ||
      RAND_bytes(nonce.data(), nonce.size()) != 1) {
    return std::nullopt;
  }
  return SealWithParams(plaintext, passphrase, salt, nonce, kDefaultLogN);
}

base::expected<std::string, OpenError> Open(base::span<const uint8_t> file,
                                            std::string_view passphrase) {
  if (file.size() > kMaxFileBytes) {
    return base::unexpected(OpenError::kTooLarge);
  }
  if (file.size() < kHeaderBytes + kTagBytes ||
      !std::equal(kMagic.begin(), kMagic.end(), file.begin())) {
    return base::unexpected(OpenError::kNotEgbak);
  }
  if (file[kVersionAt] != kFormatVersion || file[kKdfAt] != kKdfScrypt ||
      file[kRAt] != kScryptR || file[kPAt] != kScryptP ||
      file[kLogNAt] < kMinLogN || file[kLogNAt] > kMaxLogN) {
    return base::unexpected(OpenError::kUnsupportedVersion);
  }
  std::optional<std::array<uint8_t, kKeyBytes>> key = DeriveKey(
      passphrase, file.subspan(kSaltAt, kSaltBytes), file[kLogNAt]);
  if (!key) {
    return base::unexpected(OpenError::kWrongPassphraseOrDamaged);
  }

  const base::span<const uint8_t> header = file.first(kHeaderBytes);
  const base::span<const uint8_t> nonce = file.subspan(kNonceAt, kNonceBytes);
  const base::span<const uint8_t> sealed = file.subspan(kHeaderBytes);
  std::string plain(sealed.size(), '\0');
  const base::span<uint8_t> plain_bytes = base::as_writable_byte_span(plain);
  bssl::ScopedEVP_AEAD_CTX ctx;
  size_t written = 0;
  const bool ok =
      EVP_AEAD_CTX_init(ctx.get(), EVP_aead_xchacha20_poly1305(), key->data(),
                        key->size(), EVP_AEAD_DEFAULT_TAG_LENGTH,
                        nullptr) == 1 &&
      EVP_AEAD_CTX_open(ctx.get(), plain_bytes.data(), &written,
                        plain_bytes.size(), nonce.data(), nonce.size(),
                        sealed.data(), sealed.size(), header.data(),
                        header.size()) == 1;
  OPENSSL_cleanse(key->data(), key->size());
  if (!ok) {
    OPENSSL_cleanse(plain.data(), plain.size());
    return base::unexpected(OpenError::kWrongPassphraseOrDamaged);
  }
  // Why cleanse first: resize() keeps the tail bytes in the buffer.
  const base::span<uint8_t> tail = plain_bytes.subspan(written);
  OPENSSL_cleanse(tail.data(), tail.size());
  plain.resize(written);
  return plain;
}

std::string SerializeDocument(const BackupDocument& doc) {
  base::DictValue root;
  root.Set(kDocFormat, kDocFormatValue);
  root.Set(kDocVersion, int{kFormatVersion});
  root.Set(kDocCreatedAt, TimeToString(doc.created_at));
  root.Set(kDocLocalState, FilterPrefs(doc.local_state, LocalStatePrefNames(),
                              &CleanLocalStatePref));
  base::ListValue profiles;
  for (const BackupProfile& profile : doc.profiles) {
    base::DictValue p;
    p.Set(kProfileId, profile.eg_profile_id);
    p.Set(kProfileName, profile.name);
    p.Set(kProfilePrefs, FilterPrefs(profile.prefs, ProfilePrefNames(), &CleanProfilePref));
    base::ListValue passwords;
    for (const BackupPassword& pw : profile.passwords) {
      base::DictValue d;
      d.Set(kPwScheme, pw.scheme);
      d.Set(kPwSignonRealm, pw.signon_realm);
      d.Set(kPwUrl, pw.url);
      d.Set(kPwAction, pw.action);
      d.Set(kPwUsernameElement, pw.username_element);
      d.Set(kPwUsernameValue, pw.username_value);
      d.Set(kPwPasswordElement, pw.password_element);
      d.Set(kPwPasswordValue, pw.password_value);
      d.Set(kPwDisplayName, pw.display_name);
      d.Set(kPwBlocked, pw.blocked_by_user);
      d.Set(kPwDateCreated, TimeToString(pw.date_created));
      passwords.Append(std::move(d));
    }
    p.Set(kProfilePasswords, std::move(passwords));
    profiles.Append(std::move(p));
  }
  root.Set(kDocProfiles, std::move(profiles));
  // Why value_or: WriteJson fails only on binary values or a huge depth, and
  // the document has neither.
  return base::WriteJson(root).value_or(std::string());
}

std::optional<BackupDocument> ParseDocument(std::string_view json) {
  std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!root) {
    return std::nullopt;
  }
  const std::string* format = root->FindString(kDocFormat);
  std::optional<int> version = root->FindInt(kDocVersion);
  std::optional<base::Time> created =
      TimeFromString(root->FindString(kDocCreatedAt));
  const base::DictValue* local_state = root->FindDict(kDocLocalState);
  const base::ListValue* profiles = root->FindList(kDocProfiles);
  if (!format || *format != kDocFormatValue || version != kFormatVersion ||
      !created || !local_state || !profiles ||
      profiles->size() > kMaxProfiles) {
    return std::nullopt;
  }

  BackupDocument doc;
  doc.created_at = *created;
  doc.local_state =
      FilterPrefs(*local_state, LocalStatePrefNames(), &CleanLocalStatePref);
  for (const base::Value& entry : *profiles) {
    const base::DictValue* p = entry.GetIfDict();
    if (!p) {
      return std::nullopt;
    }
    const std::string* id = p->FindString(kProfileId);
    std::optional<std::u16string> name = FindString16(*p, kProfileName);
    const base::DictValue* prefs = p->FindDict(kProfilePrefs);
    const base::ListValue* passwords = p->FindList(kProfilePasswords);
    if (!id || !base::Uuid::ParseLowercase(*id).is_valid() || !name ||
        !prefs || !passwords || passwords->size() > kMaxPasswordsPerProfile) {
      return std::nullopt;
    }
    BackupProfile profile;
    profile.eg_profile_id = *id;
    profile.name = CapProfileName(std::move(*name));
    profile.prefs =
        FilterPrefs(*prefs, ProfilePrefNames(), &CleanProfilePref);
    for (const base::Value& pw_value : *passwords) {
      const base::DictValue* pw_dict = pw_value.GetIfDict();
      std::optional<BackupPassword> pw =
          pw_dict ? ParsePassword(*pw_dict) : std::nullopt;
      // Why skip, not fail: one bad entry should not cost the other logins.
      if (pw) {
        profile.passwords.push_back(std::move(*pw));
      }
    }
    doc.profiles.push_back(std::move(profile));
  }
  return doc;
}

}  // namespace eg::backup
