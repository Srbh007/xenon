// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// EgFilterListUpdater (P3-05): keeps the filter lists in Local State
// eg.filters.lists and the scriptlet/redirect resources fresh. Every list is
// fetched from eg-services (the Helium services origin) as
// <origin><path of FilterList.url> next to <that>.sha256; a list whose body
// does not hash to the published sha256 is dropped and the old file stays.
// Runs every eg.filters.update_hours (default 24) with +/- 1 h jitter, only
// while the user has Helium services switched on and consented.

#ifndef CHROME_BROWSER_EG_SHIELDS_EG_FILTER_LIST_UPDATER_H_
#define CHROME_BROWSER_EG_SHIELDS_EG_FILTER_LIST_UPDATER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "components/prefs/pref_change_registrar.h"
#include "url/gurl.h"

class PrefService;

namespace base {
class SequencedTaskRunner;
}  // namespace base

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace eg::shields {

// One entry of eg.filters.lists (architecture section 4.1 FilterList).
struct FilterListEntry {
  FilterListEntry();
  FilterListEntry(const FilterListEntry&);
  FilterListEntry& operator=(const FilterListEntry&);
  ~FilterListEntry();

  std::string id;
  std::string url;
  bool enabled = true;
  // Lower-case hex of the list file on disk; empty until first download.
  std::string sha256;
  base::Time last_updated;
};

// Reads eg.filters.lists, skipping malformed entries and bad ids.
std::vector<FilterListEntry> ReadFilterLists(const PrefService& local_state);

// Ids become file names: only [a-z0-9_-], 1 to 64 characters.
bool IsValidFilterListId(std::string_view id);

class EgFilterListUpdater {
 public:
  // Returns the prefs that hold the Helium services choice and origin
  // (helium.services.*, profile prefs), or null while no profile is loaded.
  using ServicesPrefsGetter = base::RepeatingCallback<PrefService*()>;

  // Used for the uBO resources file, which is not a FilterList.
  static constexpr char kResourcesPath[] = "/filters/resources.json";

  // Files are written on `file_task_runner`: lists to
  // `lists_dir`/<id>.txt, resources to `resources_path`.
  // `on_resources_changed` runs on this sequence after a new resources file
  // was written. A list update shows up as a change of eg.filters.lists.
  EgFilterListUpdater(
      PrefService* local_state,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      ServicesPrefsGetter services_prefs_getter,
      scoped_refptr<base::SequencedTaskRunner> file_task_runner,
      base::FilePath lists_dir,
      base::FilePath resources_path,
      base::RepeatingClosure on_resources_changed);
  EgFilterListUpdater(const EgFilterListUpdater&) = delete;
  EgFilterListUpdater& operator=(const EgFilterListUpdater&) = delete;
  ~EgFilterListUpdater();

  // Schedules the first update: when the oldest list is due, but never
  // sooner than two minutes after startup.
  void Start();

  // Pure helpers, public for tests.
  // `stored_url` is a path ("/filters/easylist.txt"; an https URL stored by
  // an older build also works, only its path and query count); it is
  // resolved against `services_origin`. nullopt when either is unusable,
  // including an empty origin (updates off).
  static std::optional<GURL> ResolveListUrl(const GURL& services_origin,
                                            std::string_view stored_url);
  // Rejects invalid and non-https origins (localhost may be http), and
  // Helium's own hosts, which must never be contacted (architecture
  // section 8).
  static bool IsAllowedServicesOrigin(const GURL& services_origin);
  // First 64 hex characters of a .sha256 file ("<hex>  <name>" allowed),
  // lower case; nullopt when the file does not start with a sha256.
  static std::optional<std::string> ParseSha256File(std::string_view body);
  static std::string Sha256Hex(std::string_view data);
  // `update_hours` is clamped to 1..168; `jitter` in [-1, 1] maps to
  // +/- 1 h. Never less than `min_delay`.
  static base::TimeDelta ComputeDelay(base::Time now,
                                      base::Time last_update,
                                      int update_hours,
                                      double jitter,
                                      base::TimeDelta min_delay);

 private:
  // One file to check: a FilterList or the resources file.
  struct Job;

  void ScheduleAfter(base::Time last_update, base::TimeDelta min_delay);
  void OnUpdateHoursChanged();
  void RunUpdate();
  void StartNextJob();
  void OnHashFetched(std::optional<std::string> body);
  void OnUnchangedFileChecked(std::string sha256, bool exists);
  void OnListFetched(std::string expected_sha256,
                     std::optional<std::string> body);
  void OnFileWritten(std::string sha256, size_t size, bool ok);
  void FinishJob();
  void MarkListUpdated(const std::string& id,
                       const std::string& sha256,
                       std::optional<size_t> size);
  void ClearListSha256(const std::string& id);
  void Fetch(const GURL& url,
             size_t max_size,
             base::OnceCallback<void(std::optional<std::string>)> callback);

  raw_ptr<PrefService> local_state_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  ServicesPrefsGetter services_prefs_getter_;
  scoped_refptr<base::SequencedTaskRunner> file_task_runner_;
  const base::FilePath lists_dir_;
  const base::FilePath resources_path_;
  base::RepeatingClosure on_resources_changed_;

  PrefChangeRegistrar pref_change_registrar_;
  base::OneShotTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  std::vector<Job> jobs_;
  bool running_ = false;
  // sha256 of the resources file written this session; the file on disk is
  // reused at startup, so a fresh session fetches it once.
  std::string resources_sha256_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<EgFilterListUpdater> weak_ptr_factory_{this};
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_EG_FILTER_LIST_UPDATER_H_
