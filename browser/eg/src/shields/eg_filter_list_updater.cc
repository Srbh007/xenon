// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/eg_filter_list_updater.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/values_util.h"
#include "base/logging.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "components/helium_services/helium_services_helpers.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "crypto/sha2.h"
#include "net/base/load_flags.h"
#include "net/base/url_util.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace eg::shields {

namespace {

namespace pn = ::eg::pref_names;

// Why 2 min: the first update must not compete with startup work.
constexpr base::TimeDelta kStartupDelay = base::Minutes(2);
// Why: no profile is loaded yet (profile picker) or it just went away.
constexpr base::TimeDelta kNoProfileRetry = base::Minutes(15);
constexpr base::TimeDelta kMaxJitter = base::Hours(1);
// EasyList is about 2 MB today; 32 MB leaves room without letting a broken
// server fill the disk.
constexpr size_t kMaxListBytes = 32u * 1024 * 1024;
constexpr size_t kMaxHashFileBytes = 1024;
constexpr size_t kSha256HexLength = 64;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_filter_list_updater", R"(
        semantics {
          sender: "Xenon Shields filter list updater"
          description:
            "Downloads the ad-block filter lists (EasyList, EasyPrivacy, "
            "uBlock filters) and the scriptlet resources, plus their sha256 "
            "files, from the Xenon services server."
          trigger:
            "Two minutes after startup when a list is due, then every "
            "eg.filters.update_hours hours (default 24) with +/- 1 h jitter."
          internal {
            contacts {
              owners: "xenon-team"
            }
          }
          user_data {
            type: NONE
          }
          data: "None. No cookies or credentials are sent."
          destination: OTHER
          destination_other: "The Xenon services server (eg-services)."
          last_reviewed: "2026-12-31"
        }
        policy {
          cookies_allowed: NO
          setting:
            "Off when Helium services or ad-block filter list downloads are "
            "turned off, or services are not agreed to, in settings."
          policy_exception_justification: "Not implemented."
        })");

bool ServicesAllowed(const PrefService& prefs) {
  // Why not helium::ShouldAccessServices(): it is not exported from the
  // helium_services component; these are the same two prefs it reads.
  // Why FindPreference: the consent pref is registered by Helium's
  // onboarding patch, which Phase 2 replaces; a missing pref means "no".
  for (const char* name : {::prefs::kHeliumServicesEnabled,
                           ::prefs::kHeliumServicesConsented}) {
    if (!prefs.FindPreference(name) || !prefs.GetBoolean(name)) {
      return false;
    }
  }
  // Build 5: Helium's "Download ad-block filter lists" switch (formerly its
  // uBlock assets switch) stops list downloads; the cached engine.dat keeps
  // blocking. Why FindPreference: if the pref is not registered there is no
  // such switch, so only the master switch above applies.
  if (prefs.FindPreference(::prefs::kHeliumUBlockAssetsEnabled) &&
      !prefs.GetBoolean(::prefs::kHeliumUBlockAssetsEnabled)) {
    return false;
  }
  return true;
}

// Runs on the file task runner.
bool WriteFileOnFileSequence(const base::FilePath& path, std::string data) {
  if (!base::CreateDirectory(path.DirName())) {
    return false;
  }
  return base::ImportantFileWriter::WriteFileAtomically(path, data);
}

}  // namespace

struct EgFilterListUpdater::Job {
  Job(std::string id,
      GURL url,
      std::string current_sha256,
      base::FilePath path);
  Job(Job&&);
  Job& operator=(Job&&);
  ~Job();

  std::string id;  // empty for the resources file
  GURL url;
  std::string current_sha256;
  base::FilePath path;
};

EgFilterListUpdater::Job::Job(std::string id,
                              GURL url,
                              std::string current_sha256,
                              base::FilePath path)
    : id(std::move(id)),
      url(std::move(url)),
      current_sha256(std::move(current_sha256)),
      path(std::move(path)) {}
EgFilterListUpdater::Job::Job(Job&&) = default;
EgFilterListUpdater::Job& EgFilterListUpdater::Job::operator=(Job&&) = default;
EgFilterListUpdater::Job::~Job() = default;

FilterListEntry::FilterListEntry() = default;
FilterListEntry::FilterListEntry(const FilterListEntry&) = default;
FilterListEntry& FilterListEntry::operator=(const FilterListEntry&) = default;
FilterListEntry::~FilterListEntry() = default;

bool IsValidFilterListId(std::string_view id) {
  if (id.empty() || id.size() > 64) {
    return false;
  }
  return std::ranges::all_of(id, [](char c) {
    return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-' ||
           c == '_';
  });
}

std::vector<FilterListEntry> ReadFilterLists(const PrefService& local_state) {
  std::vector<FilterListEntry> lists;
  for (const base::Value& value : local_state.GetList(pn::kFilterLists)) {
    const base::DictValue* dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString(pn::kFilterListId);
    const std::string* url = dict->FindString(pn::kFilterListUrl);
    if (!id || !url || !IsValidFilterListId(*id)) {
      continue;
    }
    FilterListEntry entry;
    entry.id = *id;
    entry.url = *url;
    entry.enabled = dict->FindBool(pn::kFilterListEnabled).value_or(true);
    if (const std::string* sha256 = dict->FindString(pn::kFilterListSha256)) {
      entry.sha256 = base::ToLowerASCII(*sha256);
    }
    entry.last_updated =
        base::ValueToTime(dict->Find(pn::kFilterListLastUpdated))
            .value_or(base::Time());
    lists.push_back(std::move(entry));
  }
  return lists;
}

EgFilterListUpdater::EgFilterListUpdater(
    PrefService* local_state,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    ServicesPrefsGetter services_prefs_getter,
    scoped_refptr<base::SequencedTaskRunner> file_task_runner,
    base::FilePath lists_dir,
    base::FilePath resources_path,
    base::RepeatingClosure on_resources_changed)
    : local_state_(local_state),
      url_loader_factory_(std::move(url_loader_factory)),
      services_prefs_getter_(std::move(services_prefs_getter)),
      file_task_runner_(std::move(file_task_runner)),
      lists_dir_(std::move(lists_dir)),
      resources_path_(std::move(resources_path)),
      on_resources_changed_(std::move(on_resources_changed)) {
  CHECK(local_state_);
  CHECK(file_task_runner_);
}

EgFilterListUpdater::~EgFilterListUpdater() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
}

void EgFilterListUpdater::Start() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  pref_change_registrar_.Init(local_state_);
  pref_change_registrar_.Add(
      pn::kFilterUpdateHours,
      base::BindRepeating(&EgFilterListUpdater::OnUpdateHoursChanged,
                          base::Unretained(this)));

  // Due when the oldest enabled list is due; a never-fetched list is due now.
  std::optional<base::Time> oldest;
  for (const FilterListEntry& list : ReadFilterLists(*local_state_)) {
    if (list.enabled && (!oldest || list.last_updated < *oldest)) {
      oldest = list.last_updated;
    }
  }
  ScheduleAfter(oldest.value_or(base::Time::Now()), kStartupDelay);
}

// static
std::optional<GURL> EgFilterListUpdater::ResolveListUrl(
    const GURL& services_origin,
    std::string_view stored_url) {
  if (!IsAllowedServicesOrigin(services_origin)) {
    return std::nullopt;
  }
  std::string path;
  if (stored_url.starts_with('/') && !stored_url.starts_with("//")) {
    // The default: a path on eg-services.
    path = std::string(stored_url);
  } else {
    // Why still read: a list stored by an older build has a full https URL.
    const GURL stored(stored_url);
    if (!stored.is_valid() || !stored.SchemeIs(url::kHttpsScheme)) {
      return std::nullopt;
    }
    path = stored.path();
    if (stored.has_query()) {
      path += "?";
      path += stored.query();
    }
  }
  const GURL resolved = services_origin.Resolve(path);
  if (!resolved.is_valid() ||
      !url::Origin::Create(resolved).IsSameOriginWith(
          url::Origin::Create(services_origin))) {
    return std::nullopt;
  }
  return resolved;
}

// static
bool EgFilterListUpdater::IsAllowedServicesOrigin(const GURL& services_origin) {
  // Why first: an empty origin means updates are off (no eg-services domain
  // yet, Q3); the bundled lists keep blocking.
  if (services_origin.is_empty() || !services_origin.is_valid() ||
      !services_origin.has_host()) {
    return false;
  }
  if (!services_origin.SchemeIs(url::kHttpsScheme) &&
      !net::IsLocalhost(services_origin)) {
    return false;
  }
  // Helium's default origin stays in the tree until core/services-endpoints
  // lands; our lists are not there and the host is banned. example.com is
  // the old EG_SERVICES_DOMAIN placeholder and qjz9zk Helium's "disabled" host.
  for (const char* banned :
       {"helium.imput.net", "helium.computer", "example.com", "qjz9zk"}) {
    if (services_origin.DomainIs(banned)) {
      return false;
    }
  }
  return true;
}

// static
std::optional<std::string> EgFilterListUpdater::ParseSha256File(
    std::string_view body) {
  body = base::TrimWhitespaceASCII(body, base::TRIM_LEADING);
  if (body.size() < kSha256HexLength) {
    return std::nullopt;
  }
  const std::string_view hex = body.substr(0, kSha256HexLength);
  if (!std::ranges::all_of(hex, [](char c) { return base::IsHexDigit(c); })) {
    return std::nullopt;
  }
  // The hash must be a whole token, not the start of a longer one.
  if (body.size() > kSha256HexLength &&
      !base::IsAsciiWhitespace(body[kSha256HexLength])) {
    return std::nullopt;
  }
  return base::ToLowerASCII(hex);
}

// static
std::string EgFilterListUpdater::Sha256Hex(std::string_view data) {
  return base::HexEncodeLower(crypto::SHA256Hash(base::as_byte_span(data)));
}

// static
base::TimeDelta EgFilterListUpdater::ComputeDelay(base::Time now,
                                                  base::Time last_update,
                                                  int update_hours,
                                                  double jitter,
                                                  base::TimeDelta min_delay) {
  const int hours = std::clamp(update_hours, pn::kFilterUpdateHoursMin,
                               pn::kFilterUpdateHoursMax);
  jitter = std::clamp(jitter, -1.0, 1.0);
  const base::Time due =
      last_update + base::Hours(hours) + kMaxJitter * jitter;
  return std::max(due - now, min_delay);
}

void EgFilterListUpdater::ScheduleAfter(base::Time last_update,
                                        base::TimeDelta min_delay) {
  const base::TimeDelta delay = ComputeDelay(
      base::Time::Now(), last_update,
      local_state_->GetInteger(pn::kFilterUpdateHours),
      base::RandDouble() * 2.0 - 1.0, min_delay);
  timer_.Start(FROM_HERE, delay,
               base::BindOnce(&EgFilterListUpdater::RunUpdate,
                              base::Unretained(this)));
}

void EgFilterListUpdater::OnUpdateHoursChanged() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!running_) {
    ScheduleAfter(base::Time::Now(), kStartupDelay);
  }
}

void EgFilterListUpdater::RunUpdate() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (running_) {
    return;
  }
  PrefService* services_prefs = services_prefs_getter_.Run();
  if (!services_prefs) {
    timer_.Start(FROM_HERE, kNoProfileRetry,
                 base::BindOnce(&EgFilterListUpdater::RunUpdate,
                                base::Unretained(this)));
    return;
  }
  const GURL origin = helium::GetServicesBaseURL(*services_prefs);
  if (!ServicesAllowed(*services_prefs)) {
    // Why soon: the user may agree to services in onboarding or settings.
    timer_.Start(FROM_HERE, kNoProfileRetry,
                 base::BindOnce(&EgFilterListUpdater::RunUpdate,
                                base::Unretained(this)));
    return;
  }
  if (!IsAllowedServicesOrigin(origin)) {
    // Why quiet: no usable eg-services origin yet; try next interval.
    ScheduleAfter(base::Time::Now(), kStartupDelay);
    return;
  }

  jobs_.clear();
  for (const FilterListEntry& list : ReadFilterLists(*local_state_)) {
    if (!list.enabled) {
      continue;
    }
    std::optional<GURL> url = ResolveListUrl(origin, list.url);
    if (!url) {
      LOG(WARNING) << "EG Shields: list " << list.id << " has a bad url";
      continue;
    }
    jobs_.emplace_back(list.id, *url, list.sha256,
                       lists_dir_.AppendASCII(list.id + ".txt"));
  }
  jobs_.emplace_back(std::string(), origin.Resolve(kResourcesPath),
                     resources_sha256_, resources_path_);
  // Why reversed: StartNextJob() pops from the back.
  std::ranges::reverse(jobs_);
  running_ = true;
  StartNextJob();
}

void EgFilterListUpdater::StartNextJob() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (jobs_.empty()) {
    running_ = false;
    ScheduleAfter(base::Time::Now(), kStartupDelay);
    return;
  }
  const Job& job = jobs_.back();
  Fetch(GURL(job.url.spec() + ".sha256"), kMaxHashFileBytes,
        base::BindOnce(&EgFilterListUpdater::OnHashFetched,
                       weak_ptr_factory_.GetWeakPtr()));
}

void EgFilterListUpdater::OnHashFetched(std::optional<std::string> body) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const Job& job = jobs_.back();
  std::optional<std::string> expected =
      body ? ParseSha256File(*body) : std::nullopt;
  if (!expected) {
    LOG(WARNING) << "EG Shields: no sha256 for " << job.url.spec();
    FinishJob();
    return;
  }
  if (*expected == job.current_sha256) {
    // Unchanged on the server; still download if the file went missing.
    file_task_runner_->PostTaskAndReplyWithResult(
        FROM_HERE, base::BindOnce(&base::PathExists, job.path),
        base::BindOnce(&EgFilterListUpdater::OnUnchangedFileChecked,
                       weak_ptr_factory_.GetWeakPtr(), std::move(*expected)));
    return;
  }
  Fetch(job.url, kMaxListBytes,
        base::BindOnce(&EgFilterListUpdater::OnListFetched,
                       weak_ptr_factory_.GetWeakPtr(), std::move(*expected)));
}

void EgFilterListUpdater::OnUnchangedFileChecked(std::string sha256,
                                                 bool exists) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const Job& job = jobs_.back();
  if (exists) {
    // No download, but the list counts as checked.
    if (!job.id.empty()) {
      MarkListUpdated(job.id, sha256, std::nullopt);
    }
    FinishJob();
    return;
  }
  // Why clear: if this download fails too, the next run still fetches it.
  if (!job.id.empty()) {
    ClearListSha256(job.id);
  }
  Fetch(job.url, kMaxListBytes,
        base::BindOnce(&EgFilterListUpdater::OnListFetched,
                       weak_ptr_factory_.GetWeakPtr(), std::move(sha256)));
}

void EgFilterListUpdater::OnListFetched(std::string expected_sha256,
                                        std::optional<std::string> body) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const Job& job = jobs_.back();
  if (!body) {
    LOG(WARNING) << "EG Shields: download failed for " << job.url.spec();
    FinishJob();
    return;
  }
  if (Sha256Hex(*body) != expected_sha256) {
    // A wrong sha256 keeps the old list (architecture section 4.1).
    LOG(WARNING) << "EG Shields: sha256 mismatch for " << job.url.spec()
                 << "; keeping the old file";
    FinishJob();
    return;
  }
  const size_t size = body->size();
  file_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&WriteFileOnFileSequence, job.path, std::move(*body)),
      base::BindOnce(&EgFilterListUpdater::OnFileWritten,
                     weak_ptr_factory_.GetWeakPtr(), std::move(expected_sha256),
                     size));
}

void EgFilterListUpdater::OnFileWritten(std::string sha256,
                                        size_t size,
                                        bool ok) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const Job& job = jobs_.back();
  if (!ok) {
    LOG(WARNING) << "EG Shields: could not write " << job.path;
  } else if (job.id.empty()) {
    resources_sha256_ = sha256;
    on_resources_changed_.Run();
  } else {
    // The pref change makes EgAdblockService rebuild its engine.
    MarkListUpdated(job.id, sha256, size);
  }
  FinishJob();
}

void EgFilterListUpdater::FinishJob() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  loader_.reset();
  jobs_.pop_back();
  StartNextJob();
}

void EgFilterListUpdater::MarkListUpdated(const std::string& id,
                                          const std::string& sha256,
                                          std::optional<size_t> size) {
  ScopedListPrefUpdate update(local_state_, pn::kFilterLists);
  for (base::Value& value : update.Get()) {
    base::DictValue* dict = value.GetIfDict();
    const std::string* entry_id =
        dict ? dict->FindString(pn::kFilterListId) : nullptr;
    if (!entry_id || *entry_id != id) {
      continue;
    }
    dict->Set(pn::kFilterListSha256, sha256);
    dict->Set(pn::kFilterListLastUpdated, base::TimeToValue(base::Time::Now()));
    if (size) {
      dict->Set(pn::kFilterListSizeKb, static_cast<int>((*size + 1023) / 1024));
    }
    return;
  }
}

void EgFilterListUpdater::ClearListSha256(const std::string& id) {
  ScopedListPrefUpdate update(local_state_, pn::kFilterLists);
  for (base::Value& value : update.Get()) {
    base::DictValue* dict = value.GetIfDict();
    const std::string* entry_id =
        dict ? dict->FindString(pn::kFilterListId) : nullptr;
    if (entry_id && *entry_id == id) {
      dict->Set(pn::kFilterListSha256, "");
      return;
    }
  }
}

void EgFilterListUpdater::Fetch(
    const GURL& url,
    size_t max_size,
    base::OnceCallback<void(std::optional<std::string>)> callback) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request),
                                             kTrafficAnnotation);
  loader_->SetRetryOptions(
      1, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE);
  loader_->DownloadToString(url_loader_factory_.get(), std::move(callback),
                            max_size);
}

}  // namespace eg::shields
