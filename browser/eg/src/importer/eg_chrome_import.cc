// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_import.h"

#include <stdint.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/containers/circular_deque.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/scoped_blocking_call.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/importer/eg_chrome_addresses.h"
#include "chrome/browser/eg/importer/eg_chrome_import_meta.h"
#include "chrome/browser/eg/importer/eg_chrome_passwords.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/importer/brave_external_process_importer_host.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/importer/importer_constants.h"
#include "components/autofill/core/browser/data_manager/addresses/address_data_manager.h"
#include "components/autofill/core/browser/data_manager/personal_data_manager.h"
#include "components/password_manager/core/browser/import/csv_password.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/common/password_manager_constants.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/password_manager/services/csv_password/csv_password_parser_service.h"
#include "components/password_manager/services/csv_password/public/mojom/csv_password_parser.mojom.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "components/user_data_importer/common/importer_type.h"
#include "content/public/browser/browser_thread.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace eg {

namespace {

// Why a flag and not a registry: one import at a time keeps one importer
// process and one set of writes, and both pages share it.
bool g_import_running = false;

constexpr base::TaskTraits kBlockingTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN};

// Reads a password CSV of at most kMaxPasswordsCsvBytes. Blocking.
std::optional<std::string> ReadPasswordsCsv(const base::FilePath& path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  std::optional<int64_t> size = base::GetFileSize(path);
  if (!size || *size > importer::kMaxPasswordsCsvBytes) {
    return std::nullopt;
  }
  std::string data;
  if (!base::ReadFileToString(path, &data)) {
    return std::nullopt;
  }
  return data;
}

// One queued Chrome profile.
struct Work {
  importer::ChromeProfileSource source;
  base::FilePath passwords_csv;
  // False when the requested id was not found on disk.
  bool found = false;
};

// Imports the queued Chrome profiles one by one. Owns itself: deleted after
// `on_done_` runs. Every method runs on the UI thread.
class ChromeImportJob : public ::importer::ImporterProgressObserver {
 public:
  // `requests` empty with `import_all` true: every profile found.
  ChromeImportJob(std::vector<ChromeImportRequest> requests,
                  bool import_all,
                  ChromeImportProgressCallback on_progress,
                  ChromeImportResultCallback on_result,
                  base::OnceClosure on_done)
      : requests_(std::move(requests)),
        import_all_(import_all),
        on_progress_(std::move(on_progress)),
        on_result_(std::move(on_result)),
        on_done_(std::move(on_done)) {}

  ChromeImportJob(const ChromeImportJob&) = delete;
  ChromeImportJob& operator=(const ChromeImportJob&) = delete;

  void Start() {
    DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kBlockingTraits,
        base::BindOnce(&importer::FindChromeProfilesOnDisk),
        base::BindOnce(&ChromeImportJob::OnSourcesFound,
                       weak_factory_.GetWeakPtr()));
  }

 private:
  ~ChromeImportJob() override = default;

  // ::importer::ImporterProgressObserver:
  void ImportStarted() override {}
  void ImportItemStarted(user_data_importer::ImportItem item) override {}
  void ImportItemEnded(user_data_importer::ImportItem item) override {
    ++browser_items_ended_;
    ReportProgress(browser_items_ended_ * 100 /
                   std::max(browser_items_total_, 1));
  }
  void ImportEnded() override {
    // Why post: the host calls this from inside NotifyImportEnded() and
    // deletes itself right after; the next step must not run inside it.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ChromeImportJob::OnBrowserDataImported,
                                  weak_factory_.GetWeakPtr()));
  }

  void OnSourcesFound(std::vector<importer::ChromeProfileSource> sources) {
    if (import_all_) {
      for (importer::ChromeProfileSource& source : sources) {
        queue_.push_back({std::move(source), base::FilePath(), true});
      }
    } else {
      // Why match against what is on disk: the ids come from a page, and
      // only a folder Chrome's Local State names may be read.
      for (ChromeImportRequest& request : requests_) {
        Work work;
        work.source.source_id = request.source_id;
        work.passwords_csv = std::move(request.passwords_csv);
        auto it = std::ranges::find(sources, request.source_id,
                                    &importer::ChromeProfileSource::source_id);
        if (it != sources.end()) {
          work.source = *it;
          work.found = true;
        }
        queue_.push_back(std::move(work));
      }
    }
    NextProfile();
  }

  void NextProfile() {
    if (queue_.empty() || g_browser_process->IsShuttingDown()) {
      g_import_running = false;
      std::move(on_done_).Run();
      delete this;
      return;
    }
    current_ = std::move(queue_.front());
    queue_.pop_front();
    result_ = ChromeImportResult();
    result_.source_id = current_.source.source_id;
    browser_items_total_ = (current_.source.has_bookmarks ? 1 : 0) +
                           (current_.source.has_history ? 1 : 0);
    browser_items_ended_ = 0;
    // Steps: create the profile, browser data, passwords, addresses.
    steps_total_ = 1 + (browser_items_total_ > 0 ? 1 : 0) +
                   (current_.passwords_csv.empty() ? 0 : 1) +
                   (current_.source.has_addresses ? 1 : 0);
    steps_done_ = 0;
    if (!current_.found) {
      LOG(WARNING) << "EG Chrome import: unknown source id";
      Finish(/*success=*/false);
      return;
    }
    ReportProgress(0);
    ProfileManager* profile_manager = g_browser_process->profile_manager();
    PrefService* local_state = g_browser_process->local_state();
    if (!profile_manager || !local_state) {
      Finish(/*success=*/false);
      return;
    }
    ProfileAttributesStorage& storage =
        profile_manager->GetProfileAttributesStorage();
    const base::DictValue& meta = local_state->GetDict(pref_names::kProfiles);

    // 1. A re-run: merge into the profile this Chrome profile went to before.
    std::vector<std::string> live_ids;
    base::FilePath merge_path;
    for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
      if (IsProfileDirectoryMarkedForDeletion(entry->GetPath())) {
        continue;
      }
      live_ids.push_back(entry->GetEgProfileId());
    }
    const std::string merge_id = importer::FindProfileImportedFrom(
        meta, current_.source.source_id, live_ids);
    if (!merge_id.empty()) {
      for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
        if (entry->GetEgProfileId() == merge_id) {
          merge_path = entry->GetPath();
        }
      }
    }
    if (!merge_path.empty()) {
      result_.merged = true;
      // Loads the profile if it isn't loaded; never creates a new one here
      // because the folder exists.
      profile_manager->CreateProfileAsync(
          merge_path, base::BindOnce(&ChromeImportJob::OnProfileReady,
                                     weak_factory_.GetWeakPtr()));
      return;
    }

    // 2. The first import on a fresh install: use the empty first-run
    // profile, so no unused extra profile is left behind.
    if (Profile* fresh = FindUntouchedFirstRunProfile(storage, meta)) {
      ProfileAttributesEntry* entry =
          storage.GetProfileAttributesWithPath(fresh->GetPath());
      entry->SetLocalProfileName(base::UTF8ToUTF16(current_.source.name),
                                 /*is_default_name=*/false);
      result_.reused_first_run_profile = true;
      OnProfileReady(fresh);
      return;
    }

    // 3. A new profile, unless the cap is reached.
    if (storage.GetNumberOfProfiles() >= importer::kMaxProfiles) {
      LOG(WARNING) << "EG Chrome import: profile cap reached, skipped";
      result_.skipped_profile_cap = true;
      Finish(/*success=*/false);
      return;
    }
    ProfileManager::CreateMultiProfileAsync(
        base::UTF8ToUTF16(current_.source.name),
        storage.ChooseAvatarIconIndexForNewProfile(),
        /*is_hidden=*/false,
        base::BindOnce(&ChromeImportJob::OnProfileReady,
                       weak_factory_.GetWeakPtr()));
  }

  // Returns the only profile when it is the untouched first-run one: made in
  // this browser session (IsNewProfile), still on its default name, never
  // imported into, and with no bookmarks. Else nullptr. Why so strict: a
  // profile the user already uses must never be renamed.
  static Profile* FindUntouchedFirstRunProfile(
      ProfileAttributesStorage& storage,
      const base::DictValue& meta) {
    std::vector<ProfileAttributesEntry*> entries =
        storage.GetAllProfilesAttributes();
    if (entries.size() != 1) {
      return nullptr;
    }
    ProfileAttributesEntry* entry = entries[0];
    if (!entry->IsUsingDefaultName() ||
        importer::WasImported(meta, entry->GetEgProfileId())) {
      return nullptr;
    }
    Profile* profile =
        g_browser_process->profile_manager()->GetProfileByPath(
            entry->GetPath());
    if (!profile || !profile->IsNewProfile()) {
      return nullptr;
    }
    bookmarks::BookmarkModel* bookmarks =
        BookmarkModelFactory::GetForBrowserContext(profile);
    if (!bookmarks || !bookmarks->loaded() || bookmarks->HasBookmarks()) {
      return nullptr;
    }
    return profile;
  }

  void OnProfileReady(Profile* profile) {
    if (!profile) {
      LOG(WARNING) << "EG Chrome import: no profile to import into";
      Finish(/*success=*/false);
      return;
    }
    profile_ = profile;
    // Why: the new profile has no window; without this it would be unloaded
    // while its data is still being written.
    keep_alive_ = std::make_unique<ScopedProfileKeepAlive>(
        profile, ProfileKeepAliveOrigin::kProfileCreationFlow);
    writer_ = base::MakeRefCounted<ProfileWriter>(profile);
    result_.profile_path = profile->GetPath();
    ProfileAttributesEntry* entry =
        g_browser_process->profile_manager()
            ->GetProfileAttributesStorage()
            .GetProfileAttributesWithPath(profile->GetPath());
    if (entry) {
      result_.eg_profile_id = entry->GetEgProfileId();
    }
    // Why now, before the data: if the import stops half way, a re-run
    // still merges into this profile instead of making another.
    if (!result_.eg_profile_id.empty()) {
      ScopedDictPrefUpdate update(g_browser_process->local_state(),
                                  pref_names::kProfiles);
      update->EnsureDict(result_.eg_profile_id)
          ->Set(importer::kImportedFromKey, current_.source.source_id);
    }
    StepDone();
    StartBrowserDataImport();
  }

  // Bookmarks and history through Helium's Brave importer, which reads the
  // Chrome files in a utility process and writes through `writer_`.
  void StartBrowserDataImport() {
    uint16_t items = user_data_importer::NONE;
    if (current_.source.has_bookmarks) {
      items |= user_data_importer::FAVORITES;
    }
    if (current_.source.has_history) {
      items |= user_data_importer::HISTORY;
    }
    if (items == user_data_importer::NONE) {
      StartPasswordsImport();
      return;
    }
    user_data_importer::SourceProfile source_profile;
    source_profile.importer_name = base::UTF8ToUTF16(kGoogleChromeBrowser);
    source_profile.importer_type = user_data_importer::TYPE_CHROME;
    source_profile.source_path = current_.source.path;
    source_profile.services_supported = items;
    source_profile.profile = base::UTF8ToUTF16(current_.source.name);
    source_profile.locale = g_browser_process->GetApplicationLocale();

    // The host deletes itself right after calling ImportEnded().
    auto* importer_host = new BraveExternalProcessImporterHost();
    // Why headless: no lock dialog over the welcome page; a locked source
    // ends the import of that item instead.
    importer_host->set_headless();
    importer_host->set_observer(this);
    importer_host->StartImportSettings(source_profile, profile_, items,
                                       writer_.get());
  }

  void OnBrowserDataImported() {
    if (browser_items_ended_ == 0) {
      // Why keep going: the passwords and addresses may still come over;
      // the result says the profile failed so the page can tell the user.
      browser_data_failed_ = true;
    }
    StepDone();
    StartPasswordsImport();
  }

  void StartPasswordsImport() {
    if (current_.passwords_csv.empty()) {
      StartAddressesImport();
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kBlockingTraits,
        base::BindOnce(&ReadPasswordsCsv, current_.passwords_csv),
        base::BindOnce(&ChromeImportJob::OnPasswordsCsvRead,
                       weak_factory_.GetWeakPtr()));
  }

  void OnPasswordsCsvRead(std::optional<std::string> csv) {
    if (!csv) {
      LOG(WARNING) << "EG Chrome import: password CSV missing or too big";
      StepDone();
      StartAddressesImport();
      return;
    }
    // Why the sandboxed parser: the CSV is untrusted input, and Chromium
    // parses it in a utility process, never in the browser process.
    csv_parser_ = password_manager::LaunchCSVPasswordParser();
    csv_parser_->ParseCSV(
        std::move(*csv),
        mojo::WrapCallbackWithDefaultInvokeIfNotRun(
            base::BindOnce(&ChromeImportJob::OnPasswordsParsed,
                           weak_factory_.GetWeakPtr()),
            password_manager::mojom::CSVPasswordSequencePtr()));
  }

  void OnPasswordsParsed(password_manager::mojom::CSVPasswordSequencePtr seq) {
    csv_parser_.reset();
    // Why check the pref: ProfileWriter drops passwords silently when
    // saving passwords is off, and the count must not claim them.
    const bool saving_enabled = profile_->GetPrefs()->GetBoolean(
        password_manager::prefs::kCredentialsEnableService);
    if (!seq) {
      LOG(WARNING) << "EG Chrome import: password CSV could not be parsed";
    } else if (seq->csv_passwords.size() >
               static_cast<size_t>(
                   password_manager::constants::kMaxPasswordsPerCSVFile)) {
      LOG(WARNING) << "EG Chrome import: password CSV has too many rows";
    } else if (saving_enabled) {
      for (const password_manager::CSVPassword& row : seq->csv_passwords) {
        std::optional<password_manager::PasswordForm> form =
            importer::ToImportedPasswordForm(row);
        if (!form) {
          continue;
        }
        writer_->AddPasswordForm(*form);
        ++result_.passwords_imported;
      }
    }
    StepDone();
    StartAddressesImport();
  }

  void StartAddressesImport() {
    if (!current_.source.has_addresses) {
      Finish(/*success=*/!browser_data_failed_);
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kBlockingTraits,
        base::BindOnce(
            &importer::ReadChromeAddresses,
            current_.source.path.Append(importer::kChromeWebDataFile)),
        base::BindOnce(&ChromeImportJob::OnAddressesRead,
                       weak_factory_.GetWeakPtr()));
  }

  void OnAddressesRead(std::vector<autofill::AutofillProfile> addresses) {
    autofill::PersonalDataManager* pdm =
        autofill::PersonalDataManagerFactory::GetForBrowserContext(profile_);
    if (pdm && pdm->address_data_manager().IsAutofillProfileEnabled()) {
      autofill::AddressDataManager& adm = pdm->address_data_manager();
      // Why: on a merge the saved list is needed to skip addresses already
      // there; until it has loaded they can't be compared, so none are added
      // (a later re-run adds them).
      if (result_.merged && !adm.has_initial_load_finished()) {
        LOG(WARNING) << "EG Chrome import: addresses not loaded, skipped";
        addresses.clear();
      }
      std::vector<const autofill::AutofillProfile*> saved = adm.GetProfiles();
      const std::string& locale = g_browser_process->GetApplicationLocale();
      for (const autofill::AutofillProfile& address : addresses) {
        // Why: AddProfile() drops an empty address; count only real ones.
        if (address.IsEmpty(locale) ||
            std::ranges::any_of(saved,
                                [&address](const autofill::AutofillProfile* p) {
                                  return p->Compare(address) == 0;
                                })) {
          continue;
        }
        adm.AddProfile(address);
        ++result_.addresses_imported;
      }
    }
    StepDone();
    Finish(/*success=*/!browser_data_failed_);
  }

  // Ends the current profile and moves on to the next one.
  void Finish(bool success) {
    result_.success = success;
    if (success) {
      ReportProgress(100);
    }
    on_result_.Run(result_);
    writer_.reset();
    keep_alive_.reset();
    profile_ = nullptr;
    browser_data_failed_ = false;
    NextProfile();
  }

  void StepDone() {
    ++steps_done_;
    ReportProgress(0);
  }

  // `step_percent` is how far the current step is (0 to 100).
  void ReportProgress(int step_percent) {
    const int total = std::max(steps_total_, 1);
    const int percent =
        std::clamp((steps_done_ * 100 + step_percent) / total, 0, 100);
    on_progress_.Run(current_.source.source_id, percent);
  }

  std::vector<ChromeImportRequest> requests_;
  const bool import_all_;
  ChromeImportProgressCallback on_progress_;
  ChromeImportResultCallback on_result_;
  base::OnceClosure on_done_;

  base::circular_deque<Work> queue_;
  Work current_;
  ChromeImportResult result_;
  int steps_total_ = 0;
  int steps_done_ = 0;
  int browser_items_total_ = 0;
  int browser_items_ended_ = 0;
  bool browser_data_failed_ = false;

  raw_ptr<Profile> profile_ = nullptr;
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive_;
  scoped_refptr<ProfileWriter> writer_;
  mojo::Remote<password_manager::mojom::CSVPasswordParser> csv_parser_;

  base::WeakPtrFactory<ChromeImportJob> weak_factory_{this};
};

bool StartJob(std::vector<ChromeImportRequest> requests,
              bool import_all,
              ChromeImportProgressCallback on_progress,
              ChromeImportResultCallback on_result,
              base::OnceClosure on_done) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (g_import_running) {
    return false;
  }
  g_import_running = true;
  // Owns itself; see ChromeImportJob.
  (new ChromeImportJob(std::move(requests), import_all,
                       std::move(on_progress), std::move(on_result),
                       std::move(on_done)))
      ->Start();
  return true;
}

}  // namespace

ChromeImportResult::ChromeImportResult() = default;
ChromeImportResult::ChromeImportResult(const ChromeImportResult&) = default;
ChromeImportResult& ChromeImportResult::operator=(const ChromeImportResult&) =
    default;
ChromeImportResult::~ChromeImportResult() = default;

void FindChromeProfiles(FindChromeProfilesCallback callback) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBlockingTraits,
      base::BindOnce(&importer::FindChromeProfilesOnDisk), std::move(callback));
}

bool ImportChromeProfiles(std::vector<ChromeImportRequest> requests,
                          ChromeImportProgressCallback on_progress,
                          ChromeImportResultCallback on_result,
                          base::OnceClosure on_done) {
  return StartJob(std::move(requests), /*import_all=*/false,
                  std::move(on_progress), std::move(on_result),
                  std::move(on_done));
}

bool ImportAllChromeProfiles(ChromeImportProgressCallback on_progress,
                             ChromeImportResultCallback on_result,
                             base::OnceClosure on_done) {
  return StartJob({}, /*import_all=*/true, std::move(on_progress),
                  std::move(on_result), std::move(on_done));
}

bool IsChromeImportRunning() {
  return g_import_running;
}

}  // namespace eg
