// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_import.h"

#include <stdint.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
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
#include "base/task/cancelable_task_tracker.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/scoped_blocking_call.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/autofill/personal_data_manager_factory.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/importer/eg_chrome_addresses.h"
#include "chrome/browser/eg/importer/eg_chrome_email_backfill.h"
#include "chrome/browser/eg/importer/eg_chrome_import_meta.h"
#include "chrome/browser/eg/importer/eg_chrome_passwords.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/importer/brave_external_process_importer_host.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/password_manager/factories/profile_password_store_factory.h"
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
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/password_manager/core/browser/import/csv_password.h"
#include "components/password_manager/core/browser/password_form.h"
#include "components/password_manager/core/browser/password_store/password_store_backend_error.h"
#include "components/password_manager/core/browser/password_store/password_store_consumer.h"
#include "components/password_manager/core/browser/password_store/password_store_interface.h"
#include "components/password_manager/core/browser/password_store/stored_credential.h"
#include "components/password_manager/core/common/password_manager_constants.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/password_manager/services/csv_password/csv_password_parser_service.h"
#include "components/password_manager/services/csv_password/public/mojom/csv_password_parser.mojom.h"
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
  std::string data;
  // Why the max-size read: one call that never loads more than the cap,
  // whatever the file grows to between a size check and the read.
  if (!base::ReadFileToStringWithMaxSize(
          path, &data, static_cast<size_t>(importer::kMaxPasswordsCsvBytes))) {
    return std::nullopt;
  }
  return data;
}

// Longest wait for Helium's importer to report ImportEnded(); then the
// import of that profile is cancelled and reported as failed.
constexpr base::TimeDelta kImporterWatchdog = base::Minutes(10);

// One queued Chrome profile.
struct Work {
  importer::ChromeProfileSource source;
  base::FilePath passwords_csv;
  // False when the requested id was not found on disk.
  bool found = false;
};

// Imports the queued Chrome profiles one by one. Owns itself: deleted after
// `on_done_` runs. Every method runs on the UI thread.
class ChromeImportJob : public ::importer::ImporterProgressObserver,
                        public password_manager::PasswordStoreConsumer {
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
    // Why record it: a later merge must not bring the same bookmarks or
    // visits a second time.
    if (item == user_data_importer::FAVORITES) {
      SetMetaFlag(importer::kBookmarksImportedKey);
    } else if (item == user_data_importer::HISTORY) {
      SetMetaFlag(importer::kHistoryImportedKey);
    }
    ReportProgress(browser_items_ended_ * 100 /
                   std::max(browser_items_total_, 1));
  }
  void ImportEnded() override {
    importer_watchdog_.Stop();
    importer_host_ = nullptr;
    // Why post: the host calls this from inside NotifyImportEnded() and
    // deletes itself right after; the next step must not run inside it.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ChromeImportJob::OnBrowserDataImported,
                                  weak_factory_.GetWeakPtr()));
  }

  // password_manager::PasswordStoreConsumer (the first-run check only):
  void OnGetPasswordStoreResultsOrErrorFrom(
      password_manager::PasswordStoreInterface* store,
      base::expected<std::vector<password_manager::StoredCredential>,
                     password_manager::PasswordStoreBackendError>
          results_or_error) override {
    if (!results_or_error.has_value() || !results_or_error->empty()) {
      first_run_empty_ = false;
    }
    FirstRunCheckDone();
  }

  void OnSourcesFound(std::vector<importer::ChromeProfileSource> sources) {
    if (import_all_) {
      for (importer::ChromeProfileSource& source : sources) {
        queue_.push_back({std::move(source), base::FilePath(), true});
      }
    } else {
      std::set<std::string> seen;
      // Why match against what is on disk: the ids come from a page, and
      // only a folder Chrome's Local State names may be read.
      for (ChromeImportRequest& request : requests_) {
        // Why: the same Chrome profile twice would import it twice.
        if (!seen.insert(request.source_id).second) {
          continue;
        }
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

  // Which browser items still have to come over for `current_`: those on
  // disk, minus those an earlier import already brought to the target
  // profile (`eg_profile_id` empty: none yet). Also sets the step count.
  void CountSteps(const std::string& eg_profile_id) {
    const base::DictValue& meta =
        g_browser_process->local_state()->GetDict(pref_names::kProfiles);
    import_bookmarks_ =
        current_.source.has_bookmarks &&
        !importer::GetMetaFlag(meta, eg_profile_id,
                               importer::kBookmarksImportedKey);
    import_history_ =
        current_.source.has_history &&
        !importer::GetMetaFlag(meta, eg_profile_id,
                               importer::kHistoryImportedKey);
    browser_items_total_ = (import_bookmarks_ ? 1 : 0) +
                           (import_history_ ? 1 : 0);
    // Steps: the profile, browser data, passwords, addresses.
    steps_total_ = 1 + (browser_items_total_ > 0 ? 1 : 0) +
                   (current_.passwords_csv.empty() ? 0 : 1) +
                   (current_.source.has_addresses ? 1 : 0);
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
    browser_items_ended_ = 0;
    steps_done_ = 0;
    ProfileManager* profile_manager = g_browser_process->profile_manager();
    PrefService* local_state = g_browser_process->local_state();
    if (!current_.found || !profile_manager || !local_state) {
      LOG(WARNING) << "EG Chrome import: unknown source id or no profiles";
      steps_total_ = 1;
      Finish(/*success=*/false);
      return;
    }
    CountSteps(std::string());
    ReportProgress(0);
    ProfileAttributesStorage& storage =
        profile_manager->GetProfileAttributesStorage();
    const base::DictValue& meta = local_state->GetDict(pref_names::kProfiles);

    // 1. A re-run: merge into the profile this Chrome profile went to before.
    std::vector<std::string> live_ids;
    for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
      if (!IsProfileDirectoryMarkedForDeletion(entry->GetPath())) {
        live_ids.push_back(entry->GetEgProfileId());
      }
    }
    const std::string merge_id = importer::FindProfileImportedFrom(
        meta, current_.source.source_id, live_ids);
    base::FilePath merge_path;
    for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
      if (!merge_id.empty() && entry->GetEgProfileId() == merge_id) {
        merge_path = entry->GetPath();
      }
    }
    if (!merge_path.empty()) {
      result_.merged = true;
      // Loads the profile if it isn't loaded; it exists, so nothing is made.
      profile_manager->CreateProfileAsync(
          merge_path, base::BindOnce(&ChromeImportJob::OnProfileReady,
                                     weak_factory_.GetWeakPtr()));
      return;
    }

    // 2. The first import on a fresh install: the empty first-run profile
    // is used, so no unused extra profile is left behind.
    if (Profile* candidate = FindFirstRunCandidate(storage, meta)) {
      CheckFirstRunProfileIsEmpty(candidate);
      return;
    }
    CreateNewProfile();
  }

  // 3. A new profile, unless the cap is reached.
  void CreateNewProfile() {
    ProfileAttributesStorage& storage =
        g_browser_process->profile_manager()->GetProfileAttributesStorage();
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

  // Returns the only profile when it may be the untouched first-run one:
  // made in this browser session (IsNewProfile), still on its default name,
  // never imported into, and with no bookmarks. History and passwords are
  // checked next (async). Why so strict: a profile the user already uses
  // must never be renamed.
  static Profile* FindFirstRunCandidate(ProfileAttributesStorage& storage,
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

  // Asks history and the password store whether `profile` is empty; then
  // FirstRunCheckDone() uses it or makes a new profile.
  void CheckFirstRunProfileIsEmpty(Profile* profile) {
    history::HistoryService* history = HistoryServiceFactory::GetForProfile(
        profile, ServiceAccessType::EXPLICIT_ACCESS);
    scoped_refptr<password_manager::PasswordStoreInterface> store =
        ProfilePasswordStoreFactory::GetForProfile(
            profile, ServiceAccessType::EXPLICIT_ACCESS);
    if (!history || !store) {
      CreateNewProfile();
      return;
    }
    first_run_candidate_ = profile;
    keep_alive_ = std::make_unique<ScopedProfileKeepAlive>(
        profile, ProfileKeepAliveOrigin::kProfileCreationFlow);
    first_run_empty_ = true;
    first_run_checks_left_ = 2;
    history->GetHistoryCount(
        base::Time(), base::Time::Max(),
        history::VisitQuery404sPolicy::kInclude404s,
        base::BindOnce(&ChromeImportJob::OnFirstRunHistoryCount,
                       weak_factory_.GetWeakPtr()),
        &history_tracker_);
    store->GetAllLogins(weak_factory_.GetWeakPtr());
  }

  void OnFirstRunHistoryCount(history::HistoryCountResult result) {
    if (!result.success || result.count > 0) {
      first_run_empty_ = false;
    }
    FirstRunCheckDone();
  }

  void FirstRunCheckDone() {
    if (--first_run_checks_left_ > 0) {
      return;
    }
    Profile* profile = first_run_candidate_;
    first_run_candidate_ = nullptr;
    if (!first_run_empty_) {
      keep_alive_.reset();
      CreateNewProfile();
      return;
    }
    ProfileAttributesEntry* entry =
        g_browser_process->profile_manager()
            ->GetProfileAttributesStorage()
            .GetProfileAttributesWithPath(profile->GetPath());
    if (!entry) {
      keep_alive_.reset();
      CreateNewProfile();
      return;
    }
    entry->SetLocalProfileName(base::UTF8ToUTF16(current_.source.name),
                               /*is_default_name=*/false);
    result_.reused_first_run_profile = true;
    OnProfileReady(profile);
  }

  void OnProfileReady(Profile* profile) {
    if (!profile) {
      LOG(WARNING) << "EG Chrome import: no profile to import into";
      Finish(/*success=*/false);
      return;
    }
    profile_ = profile;
    result_.profile_path = profile->GetPath();
    ProfileAttributesEntry* entry =
        g_browser_process->profile_manager()
            ->GetProfileAttributesStorage()
            .GetProfileAttributesWithPath(profile->GetPath());
    if (entry) {
      result_.eg_profile_id = entry->GetEgProfileId();
    }
    // Why an error: without the id the import can't be recorded, and a
    // re-run would make a second profile.
    if (result_.eg_profile_id.empty()) {
      LOG(WARNING) << "EG Chrome import: profile has no eg_profile_id";
      Finish(/*success=*/false);
      return;
    }
    // Why: a new profile has no window; without this it would be unloaded
    // while its data is still being written.
    keep_alive_ = std::make_unique<ScopedProfileKeepAlive>(
        profile, ProfileKeepAliveOrigin::kProfileCreationFlow);
    writer_ = base::MakeRefCounted<ProfileWriter>(profile);
    // Why now, before the data: if the import stops half way, a re-run
    // still merges into this profile instead of making another.
    {
      ScopedDictPrefUpdate update(g_browser_process->local_state(),
                                  pref_names::kProfiles);
      update->EnsureDict(result_.eg_profile_id)
          ->Set(importer::kImportedFromKey, current_.source.source_id);
    }
    // Build 6 (D11): the Chrome profile's Google account, so the user sees
    // which e-mail to sign in with. Nothing is written when it has none.
    google_account::WriteGoogleIdentity(
        *g_browser_process->local_state(), result_.eg_profile_id,
        current_.source.email, current_.source.gaia_name,
        current_.source.gaia_given_name);
    CountSteps(result_.eg_profile_id);
    StepDone();
    StartPictureImport();
  }

  // Chrome's local account photo becomes the profile's Google avatar
  // (decoded on the thread pool); then the browser data.
  void StartPictureImport() {
    if (current_.source.picture_path.empty()) {
      StartBrowserDataImport();
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kBlockingTraits,
        base::BindOnce(&importer::ReadChromePicture,
                       current_.source.picture_path),
        base::BindOnce(&ChromeImportJob::OnPictureRead,
                       weak_factory_.GetWeakPtr()));
  }

  void OnPictureRead(SkBitmap bitmap) {
    // Why no failure: a missing or bad photo leaves the default avatar.
    importer::ApplyChromePicture(profile_, bitmap);
    StartBrowserDataImport();
  }

  // Sets the bool `key` in the target profile's EgProfileMeta.
  void SetMetaFlag(const char* key) {
    if (result_.eg_profile_id.empty()) {
      return;
    }
    ScopedDictPrefUpdate update(g_browser_process->local_state(),
                                pref_names::kProfiles);
    update->EnsureDict(result_.eg_profile_id)->Set(key, true);
  }

  // Bookmarks and history through Helium's Brave importer, which reads the
  // Chrome files in a utility process and writes through `writer_`.
  void StartBrowserDataImport() {
    uint16_t items = user_data_importer::NONE;
    if (import_bookmarks_) {
      items |= user_data_importer::FAVORITES;
    }
    if (import_history_) {
      items |= user_data_importer::HISTORY;
    }
    if (items == user_data_importer::NONE) {
      StartPasswordsImport();
      return;
    }
    user_data_importer::SourceProfile source_profile;
    source_profile.importer_name = base::UTF8ToUTF16(std::string_view(kGoogleChromeBrowser));
    source_profile.importer_type = user_data_importer::TYPE_CHROME;
    source_profile.source_path = current_.source.path;
    source_profile.services_supported = items;
    source_profile.profile = base::UTF8ToUTF16(current_.source.name);
    source_profile.locale = g_browser_process->GetApplicationLocale();

    // The host deletes itself right after calling ImportEnded().
    importer_host_ = new BraveExternalProcessImporterHost();
    // Why headless: no lock dialog over the welcome page; a locked source
    // ends the import of that item instead.
    importer_host_->set_headless();
    importer_host_->set_observer(this);
    // Why a watchdog: if the utility process hangs, ImportEnded() never
    // comes and the one-at-a-time import would stay blocked for good.
    importer_watchdog_.Start(FROM_HERE, kImporterWatchdog,
                             base::BindOnce(&ChromeImportJob::OnImporterHung,
                                            base::Unretained(this)));
    // Why a local: ImportEnded() may run inside StartImportSettings() (a
    // cancel there) and clear `importer_host_`.
    BraveExternalProcessImporterHost* host = importer_host_;
    host->StartImportSettings(source_profile, profile_, items, writer_.get());
  }

  // The importer did not finish in time: cancel it (the host then calls
  // ImportEnded() and deletes itself) and mark the profile as failed.
  void OnImporterHung() {
    LOG(WARNING) << "EG Chrome import: importer timed out, cancelled";
    browser_data_failed_ = true;
    if (importer_host_) {
      BraveExternalProcessImporterHost* host = importer_host_;
      host->Cancel();
    }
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
    // Why: only a Chrome password export is read, never any other file a
    // page names.
    if (!current_.passwords_csv.MatchesExtension(FILE_PATH_LITERAL(".csv"))) {
      LOG(WARNING) << "EG Chrome import: password file is not a .csv";
      StepDone();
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
    import_bookmarks_ = false;
    import_history_ = false;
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
  bool import_bookmarks_ = false;
  bool import_history_ = false;

  // The first-run check (CheckFirstRunProfileIsEmpty()).
  raw_ptr<Profile> first_run_candidate_ = nullptr;
  bool first_run_empty_ = false;
  int first_run_checks_left_ = 0;
  base::CancelableTaskTracker history_tracker_;

  raw_ptr<Profile> profile_ = nullptr;
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive_;
  scoped_refptr<ProfileWriter> writer_;
  mojo::Remote<password_manager::mojom::CSVPasswordParser> csv_parser_;
  // Owned by itself; set only between StartImportSettings() and
  // ImportEnded().
  raw_ptr<BraveExternalProcessImporterHost> importer_host_ = nullptr;
  base::OneShotTimer importer_watchdog_;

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
