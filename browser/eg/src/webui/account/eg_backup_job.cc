// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/account/eg_backup_job.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/stringprintf.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/pref_names.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_store/password_store_consumer.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/browser/password_string.h"
#include "components/prefs/pref_service.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profile_id/eg_profile_id_restore.h"
#include "chrome/browser/eg/webui/account/egbak_validate.h"
#include "url/gurl.h"

namespace eg::backup {

namespace {

using eg::mojom::BackupResult;
using password_manager::PasswordForm;
using password_manager::StoredCredential;

ProfileAttributesStorage& Storage() {
  return g_browser_process->profile_manager()->GetProfileAttributesStorage();
}

ProfileAttributesEntry* FindEntryByEgId(const std::string& eg_profile_id) {
  for (ProfileAttributesEntry* entry : Storage().GetAllProfilesAttributes()) {
    // Omitted entries count too: the restore un-omits one with the file's
    // id rather than creating a second profile with the same id.
    if (entry->GetEgProfileId() == eg_profile_id) {
      return entry;
    }
  }
  return nullptr;
}

// Copies the allowed prefs of `prefs` into `out`.
void ReadPrefs(const PrefService& prefs,
               base::span<const std::string_view> names,
               base::DictValue& out) {
  for (std::string_view name : names) {
    const PrefService::Preference* pref = prefs.FindPreference(name);
    if (pref && pref->GetValue()) {
      out.Set(name, pref->GetValue()->Clone());
    }
  }
}

// Writes one backed-up pref; ParseDocument() already checked the value
// field by field (egbak_validate.h). Why the checks here: a pref this build
// doesn't register, a managed one, or a value of another type is skipped
// instead of tripping PrefService. Collections keyed by id or origin are
// merged so this PC keeps what the file doesn't have.
void WritePref(PrefService& prefs,
               std::string_view name,
               const base::Value& value) {
  const PrefService::Preference* pref = prefs.FindPreference(name);
  if (!pref || !pref->IsUserModifiable() || pref->GetType() != value.type()) {
    return;
  }
  if (name == eg::pref_names::kProfiles) {
    prefs.SetDict(name, MergeProfileMeta(prefs.GetDict(name), value.GetDict()));
  } else if (name == eg::pref_names::kLinkRules) {
    prefs.SetList(name, MergeLinkRules(prefs.GetList(name), value.GetList()));
  } else if (name == eg::pref_names::kShieldsEnabled) {
    // Why: a restore may turn shields on, never off.
    if (value.GetBool()) {
      prefs.SetBoolean(name, true);
    }
  } else if (name == eg::pref_names::kShieldsSites) {
    prefs.SetDict(name,
                  MergeShieldsSites(prefs.GetDict(name), value.GetDict()));
  } else {
    prefs.Set(name, value);
  }
}

BackupPassword ToBackup(const StoredCredential& form) {
  BackupPassword pw;
  pw.scheme = static_cast<int>(form.scheme);
  pw.signon_realm = form.signon_realm;
  pw.url = form.url.spec();
  pw.action = form.action.spec();
  pw.username_element = form.username_element;
  pw.username_value = form.username_value;
  pw.password_element = form.password_element;
  pw.password_value = form.password_value.value();
  pw.display_name = form.display_name;
  pw.blocked_by_user = form.blocked_by_user;
  pw.date_created = form.date_created;
  return pw;
}

StoredCredential FromBackup(const BackupPassword& pw) {
  StoredCredential form;
  form.scheme = static_cast<PasswordForm::Scheme>(pw.scheme);
  form.signon_realm = pw.signon_realm;
  form.url = GURL(pw.url);
  form.action = GURL(pw.action);
  form.username_element = pw.username_element;
  form.username_value = pw.username_value;
  form.password_element = pw.password_element;
  form.password_value =
      password_manager::PasswordString(std::u16string(pw.password_value));
  form.display_name = pw.display_name;
  form.blocked_by_user = pw.blocked_by_user;
  form.date_created = pw.date_created;
  form.date_password_modified = pw.date_created;
  form.type = PasswordForm::Type::kImported;
  form.in_store = PasswordForm::Store::kProfileStore;
  return form;
}

// Thread pool: JSON -> encrypted file. Clears the JSON (it holds passwords).
std::optional<std::vector<uint8_t>> SealOnPool(std::string json,
                                               std::string passphrase) {
  std::optional<std::vector<uint8_t>> file = Seal(json, passphrase);
  std::fill(json.begin(), json.end(), '\0');
  std::fill(passphrase.begin(), passphrase.end(), '\0');
  return file;
}

BackupResult ToResult(OpenError error) {
  switch (error) {
    case OpenError::kNotEgbak:
      return BackupResult::kNotEgbak;
    case OpenError::kUnsupportedVersion:
      return BackupResult::kUnsupportedVersion;
    case OpenError::kTooLarge:
      return BackupResult::kTooLarge;
    case OpenError::kWrongPassphraseOrDamaged:
    case OpenError::kBadDocument:
      return BackupResult::kWrongPassphraseOrDamaged;
  }
  return BackupResult::kFailed;
}

// Thread pool: encrypted file -> checked document.
base::expected<BackupDocument, BackupResult> OpenOnPool(
    std::vector<uint8_t> file,
    std::string passphrase) {
  base::expected<std::string, OpenError> json = Open(file, passphrase);
  std::fill(passphrase.begin(), passphrase.end(), '\0');
  if (!json.has_value()) {
    return base::unexpected(ToResult(json.error()));
  }
  std::optional<BackupDocument> doc = ParseDocument(*json);
  std::fill(json->begin(), json->end(), '\0');
  if (!doc) {
    // Why: the passphrase was right, so the writer was broken or hostile.
    LOG(WARNING) << "eg-account: .egbak opened but its document is invalid";
    return base::unexpected(BackupResult::kWrongPassphraseOrDamaged);
  }
  return std::move(*doc);
}

constexpr base::TaskTraits kPoolTraits = {base::TaskPriority::USER_VISIBLE};

}  // namespace

// Reads one profile's saved passwords; PasswordStoreConsumer wants a
// WeakPtr, so this small object owns the callback.
class EgBackupJob::PasswordReader
    : public password_manager::PasswordStoreConsumer {
 public:
  using DoneCallback = base::OnceCallback<void(std::vector<BackupPassword>)>;

  explicit PasswordReader(DoneCallback done) : done_(std::move(done)) {}
  ~PasswordReader() override = default;

  base::WeakPtr<password_manager::PasswordStoreConsumer> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // password_manager::PasswordStoreConsumer:
  void OnGetPasswordStoreResultsOrErrorFrom(
      password_manager::PasswordStoreInterface* store,
      base::expected<std::vector<StoredCredential>,
                     password_manager::PasswordStoreBackendError>
          results_or_error) override {
    std::vector<BackupPassword> passwords;
    if (results_or_error.has_value()) {
      for (const StoredCredential& form : *results_or_error) {
        // Why skip federated sign-ins: they carry no password to restore.
        if (form.federation_origin.IsValid()) {
          continue;
        }
        passwords.push_back(ToBackup(form));
      }
    } else {
      LOG(WARNING) << "eg-account: a profile's password store could not be "
                      "read; its passwords are not in the backup";
    }
    if (done_) {
      std::move(done_).Run(std::move(passwords));
    }
  }

 private:
  DoneCallback done_;
  base::WeakPtrFactory<PasswordReader> weak_factory_{this};
};

EgBackupJob::EgBackupJob() = default;

EgBackupJob::~EgBackupJob() {
  std::fill(passphrase_.begin(), passphrase_.end(), '\0');
  current_profile_ = nullptr;
}

// static
std::string EgBackupJob::MakeFileName(base::Time now) {
  base::Time::Exploded t;
  now.LocalExplode(&t);
  return base::StringPrintf("xenon-backup-%04d-%02d-%02d-%02d%02d.%s", t.year,
                            t.month, t.day_of_month, t.hour, t.minute,
                            kFileExtension);
}

// ---- Backup ----------------------------------------------------------------

void EgBackupJob::Backup(std::string passphrase, BackupCallback callback) {
  backup_callback_ = std::move(callback);
  if (passphrase.size() < kMinPassphraseChars) {
    std::move(backup_callback_).Run(BackupResult::kPassphraseTooShort, {});
    return;
  }
  passphrase_ = std::move(passphrase);
  doc_.created_at = base::Time::Now();
  ReadPrefs(*g_browser_process->local_state(), LocalStatePrefNames(),
            doc_.local_state);
  for (ProfileAttributesEntry* entry : Storage().GetAllProfilesAttributes()) {
    // Why: omitted entries are hidden or half-made profiles, not the user's.
    if (!entry->IsOmitted()) {
      pending_paths_.push_back(entry->GetPath());
    }
  }
  BackupNextProfile();
}

void EgBackupJob::BackupNextProfile() {
  if (next_index_ >= pending_paths_.size()) {
    std::string json = SerializeDocument(doc_);
    doc_ = BackupDocument();
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kPoolTraits,
        base::BindOnce(&SealOnPool, std::move(json), std::move(passphrase_)),
        base::BindOnce(&EgBackupJob::OnSealed, weak_factory_.GetWeakPtr()));
    passphrase_.clear();
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  const base::FilePath& path = pending_paths_[next_index_];
  if (Profile* loaded = manager->GetProfileByPath(path)) {
    OnBackupProfileLoaded(loaded);
    return;
  }
  if (!manager->LoadProfileByPath(
          path, /*incognito=*/false,
          base::BindOnce(&EgBackupJob::OnBackupProfileLoaded,
                         weak_factory_.GetWeakPtr()))) {
    OnBackupProfileLoaded(nullptr);
  }
}

void EgBackupJob::OnBackupProfileLoaded(Profile* profile) {
  keep_alive_ =
      profile ? ScopedProfileKeepAlive::TryAcquire(
                    // Why this origin: a short read of the profile's data,
                    // like the statistics the profile menu gathers.
                    profile, ProfileKeepAliveOrigin::kProfileStatistics)
              : nullptr;
  scoped_refptr<password_manager::PasswordStoreInterface> store =
      keep_alive_ ? ProfilePasswordStoreFactory::GetForProfile(
                        profile, ServiceAccessType::EXPLICIT_ACCESS)
                  : nullptr;
  if (!keep_alive_) {
    LOG(WARNING) << "eg-account: a profile could not be loaded for backup";
    ++next_index_;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&EgBackupJob::BackupNextProfile,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  current_profile_ = profile;
  if (!store) {
    OnPasswordsRead({});
    return;
  }
  reader_ = std::make_unique<PasswordReader>(base::BindOnce(
      &EgBackupJob::OnPasswordsRead, weak_factory_.GetWeakPtr()));
  store->GetAllLogins(reader_->GetWeakPtr());
}

void EgBackupJob::OnPasswordsRead(std::vector<BackupPassword> passwords) {
  Profile* profile = current_profile_;
  ProfileAttributesEntry* entry =
      Storage().GetProfileAttributesWithPath(profile->GetPath());
  const std::string eg_id = entry ? entry->GetEgProfileId() : std::string();
  // Why skip a profile without a valid id: a restore matches by it.
  if (base::Uuid::ParseLowercase(eg_id).is_valid()) {
    BackupProfile saved;
    saved.eg_profile_id = eg_id;
    saved.name = entry->GetLocalProfileName();
    ReadPrefs(*profile->GetPrefs(), ProfilePrefNames(), saved.prefs);
    saved.passwords = std::move(passwords);
    doc_.profiles.push_back(std::move(saved));
  }
  current_profile_ = nullptr;
  keep_alive_.reset();
  // Why DeleteSoon: this runs inside the reader's own callback.
  if (reader_) {
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(reader_));
  }
  ++next_index_;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&EgBackupJob::BackupNextProfile,
                                weak_factory_.GetWeakPtr()));
}

void EgBackupJob::OnSealed(std::optional<std::vector<uint8_t>> file) {
  if (!file) {
    LOG(ERROR) << "eg-account: encrypting the backup failed";
    std::move(backup_callback_).Run(BackupResult::kFailed, {});
    return;
  }
  std::move(backup_callback_).Run(BackupResult::kOk, std::move(*file));
}

// ---- Restore ---------------------------------------------------------------

void EgBackupJob::Restore(std::vector<uint8_t> file,
                          std::string passphrase,
                          RestoreCallback callback) {
  restore_callback_ = std::move(callback);
  if (file.size() > kMaxFileBytes) {
    FinishRestore(BackupResult::kTooLarge);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kPoolTraits,
      base::BindOnce(&OpenOnPool, std::move(file), std::move(passphrase)),
      base::BindOnce(&EgBackupJob::OnOpened, weak_factory_.GetWeakPtr()));
}

void EgBackupJob::OnOpened(base::expected<BackupDocument, BackupResult> doc) {
  if (!doc.has_value()) {
    FinishRestore(doc.error());
    return;
  }
  doc_ = std::move(*doc);
  PrefService& local_state = *g_browser_process->local_state();
  for (const auto [name, value] : doc_.local_state) {
    WritePref(local_state, name, value);
  }
  next_index_ = 0;
  RestoreNextProfile();
}

void EgBackupJob::RestoreNextProfile() {
  if (next_index_ >= doc_.profiles.size()) {
    FinishRestore(BackupResult::kOk);
    return;
  }
  const BackupProfile& saved = doc_.profiles[next_index_];
  ProfileManager* manager = g_browser_process->profile_manager();
  unomitted_ = false;
  if (ProfileAttributesEntry* entry = FindEntryByEgId(saved.eg_profile_id)) {
    creating_ = false;
    if (entry->IsOmitted()) {
      entry->SetIsOmitted(false);
      unomitted_ = true;
    }
    if (Profile* loaded = manager->GetProfileByPath(entry->GetPath())) {
      OnRestoreProfileReady(loaded);
      return;
    }
    if (!manager->LoadProfileByPath(
            entry->GetPath(), /*incognito=*/false,
            base::BindOnce(&EgBackupJob::OnRestoreProfileReady,
                           weak_factory_.GetWeakPtr()))) {
      OnRestoreProfileReady(nullptr);
    }
    return;
  }
  creating_ = true;
  ProfileManager::CreateMultiProfileAsync(
      saved.name, Storage().ChooseAvatarIconIndexForNewProfile(),
      /*is_hidden=*/false,
      base::BindOnce(&EgBackupJob::OnRestoreProfileReady,
                     weak_factory_.GetWeakPtr()));
}

void EgBackupJob::OnRestoreProfileReady(Profile* profile) {
  const BackupProfile& saved = doc_.profiles[next_index_];
  keep_alive_ = profile ? ScopedProfileKeepAlive::TryAcquire(
                              profile, ProfileKeepAliveOrigin::kProfileStatistics)
                        : nullptr;
  if (!keep_alive_) {
    LOG(WARNING) << "eg-account: a backed-up profile could not be opened";
    OnPasswordsAdded();
    return;
  }
  current_profile_ = profile;
  if (unomitted_ && !profile->GetPrefs()->GetBoolean(
                        prefs::kForceEphemeralProfiles)) {
    // Why: an omitted entry is ephemeral, and its data (the restored
    // passwords included) would be deleted when it closes.
    if (ProfileAttributesEntry* entry =
            Storage().GetProfileAttributesWithPath(profile->GetPath())) {
      entry->SetIsEphemeral(false);
    }
  }
  if (creating_) {
    // A restored profile gets its old id back, or sync and the next restore
    // can't match it; the helper also moves what was keyed by the new id.
    if (ProfileAttributesEntry* entry =
            Storage().GetProfileAttributesWithPath(profile->GetPath())) {
      eg::SetEgProfileIdForRestore(*entry, *g_browser_process->local_state(),
                                   saved.eg_profile_id);
    }
  }
  for (const auto [name, value] : saved.prefs) {
    WritePref(*profile->GetPrefs(), name, value);
  }
  ++restored_profiles_;

  scoped_refptr<password_manager::PasswordStoreInterface> store =
      ProfilePasswordStoreFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS);
  if (!store || saved.passwords.empty()) {
    OnPasswordsAdded();
    return;
  }
  std::vector<StoredCredential> forms;
  forms.reserve(saved.passwords.size());
  for (const BackupPassword& pw : saved.passwords) {
    forms.push_back(FromBackup(pw));
  }
  restored_passwords_ += static_cast<uint32_t>(forms.size());
  // Why AddLogins: a login with the same primary key (realm, url, fields,
  // username) replaces the one on this PC, so a restore never duplicates.
  store->AddLogins(std::move(forms),
                   base::BindOnce(&EgBackupJob::OnPasswordsAdded,
                                  weak_factory_.GetWeakPtr()));
}

void EgBackupJob::OnPasswordsAdded() {
  current_profile_ = nullptr;
  keep_alive_.reset();
  ++next_index_;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&EgBackupJob::RestoreNextProfile,
                                weak_factory_.GetWeakPtr()));
}

void EgBackupJob::FinishRestore(BackupResult result) {
  // Why: the document holds every password in plain text.
  doc_ = BackupDocument();
  std::move(restore_callback_)
      .Run(result, restored_profiles_, restored_passwords_);
}

}  // namespace eg::backup
