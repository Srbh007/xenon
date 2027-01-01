// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Writes and restores the .egbak backup (P4-15) for every profile on this
// PC, fully offline. Backup: each profile in turn is loaded (kept alive only
// while it is read), its saved passwords and Xenon profile prefs are read,
// then the document is encrypted on the thread pool. Restore: the file is
// opened on the thread pool, then each backed-up profile is matched by
// eg_profile_id (a missing one is created with that id) and gets its prefs
// and passwords back. One job at a time; deleting the job cancels it.

#ifndef CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_BACKUP_JOB_H_
#define CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_BACKUP_JOB_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "chrome/browser/eg/webui/account/eg_account.mojom.h"
#include "chrome/browser/eg/webui/account/egbak_format.h"

class Profile;
class ScopedProfileKeepAlive;

namespace eg::backup {

class EgBackupJob {
 public:
  using BackupCallback =
      base::OnceCallback<void(eg::mojom::BackupResult,
                              std::vector<uint8_t> file)>;
  using RestoreCallback = base::OnceCallback<
      void(eg::mojom::BackupResult, uint32_t profiles, uint32_t passwords)>;

  EgBackupJob();
  EgBackupJob(const EgBackupJob&) = delete;
  EgBackupJob& operator=(const EgBackupJob&) = delete;
  ~EgBackupJob();

  // Call one of these once per job.
  void Backup(std::string passphrase, BackupCallback callback);
  void Restore(std::vector<uint8_t> file,
               std::string passphrase,
               RestoreCallback callback);

  // "xenon-backup-YYYY-MM-DD-HHMM.egbak", local time.
  static std::string MakeFileName(base::Time now);

 private:
  class PasswordReader;

  // Backup steps.
  void BackupNextProfile();
  void OnBackupProfileLoaded(Profile* profile);
  void OnPasswordsRead(std::vector<BackupPassword> passwords);
  void OnSealed(std::optional<std::vector<uint8_t>> file);

  // Restore steps.
  void OnOpened(base::expected<BackupDocument, eg::mojom::BackupResult> doc);
  void RestoreNextProfile();
  void OnRestoreProfileReady(Profile* profile);
  void OnPasswordsAdded();
  void FinishRestore(eg::mojom::BackupResult result);

  // Profiles still to visit (backup: paths; restore: index into doc_).
  std::vector<base::FilePath> pending_paths_;
  size_t next_index_ = 0;
  // The profile being read or written, held so it isn't destroyed meanwhile.
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive_;
  // That profile; valid while keep_alive_ is held.
  raw_ptr<Profile> current_profile_ = nullptr;
  // Restore: the current profile is being created (not found by id).
  bool creating_ = false;
  // Restore: the current profile was an omitted (ephemeral) entry with the
  // file's id, now un-omitted; made non-ephemeral once loaded if policy
  // allows.
  bool unomitted_ = false;
  std::unique_ptr<PasswordReader> reader_;

  std::string passphrase_;
  BackupDocument doc_;
  uint32_t restored_profiles_ = 0;
  uint32_t restored_passwords_ = 0;

  BackupCallback backup_callback_;
  RestoreCallback restore_callback_;
  base::WeakPtrFactory<EgBackupJob> weak_factory_{this};
};

}  // namespace eg::backup

#endif  // CHROME_BROWSER_EG_WEBUI_ACCOUNT_EG_BACKUP_JOB_H_
