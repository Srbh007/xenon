// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields/eg_adblock_service.h"

#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_view_util.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/shields/eg_adblock_engine.h"
#include "chrome/browser/eg/shields/eg_once_reply.h"
#include "chrome/common/chrome_paths.h"
#include "components/prefs/pref_service.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "url/gurl.h"

namespace eg::shields {

namespace {

constexpr base::FilePath::CharType kDataDirName[] =
    FILE_PATH_LITERAL("EgShields");
constexpr base::FilePath::CharType kEngineFile[] =
    FILE_PATH_LITERAL("engine.dat");
constexpr base::FilePath::CharType kEngineKeyFile[] =
    FILE_PATH_LITERAL("engine.key");
constexpr base::FilePath::CharType kResourcesFile[] =
    FILE_PATH_LITERAL("resources.json");
constexpr base::FilePath::CharType kListsDir[] = FILE_PATH_LITERAL("lists");
// Bump when the cache format or the engine options change.
constexpr char kCacheKeyVersion[] = "eg-adblock-v1";
constexpr base::TimeDelta kRebuildDelay = base::Seconds(5);
constexpr size_t kMaxListBytes = 32u * 1024 * 1024;
constexpr size_t kMaxResourcesBytes = 16u * 1024 * 1024;
constexpr size_t kMaxKeyBytes = 64u * 1024;

std::unique_ptr<EgAdblockService>& Instance() {
  static base::NoDestructor<std::unique_ptr<EgAdblockService>> instance;
  return *instance;
}

std::vector<std::string> DownloadedListIds(
    const std::vector<FilterListEntry>& lists) {
  std::vector<std::string> ids;
  for (const FilterListEntry& list : lists) {
    if (list.enabled && !list.sha256.empty()) {
      ids.push_back(list.id);
    }
  }
  return ids;
}

// Runs on the engine sequence: file reads and writes and the compile.
EgAdblockService::LoadState LoadOnEngineSequence(
    EgAdblockEngine* engine,
    const base::FilePath& data_dir,
    const std::string& cache_key,
    const std::vector<std::string>& list_ids) {
  using LoadState = EgAdblockService::LoadState;
  base::CreateDirectory(data_dir);
  const base::FilePath dat_path = data_dir.Append(kEngineFile);
  const base::FilePath key_path = data_dir.Append(kEngineKeyFile);

  std::string resources;
  if (base::ReadFileToStringWithMaxSize(data_dir.Append(kResourcesFile),
                                        &resources, kMaxResourcesBytes)) {
    engine->UseResources(resources);
  }

  std::string stored_key;
  if (!list_ids.empty() &&
      base::ReadFileToStringWithMaxSize(key_path, &stored_key, kMaxKeyBytes) &&
      stored_key == cache_key) {
    std::optional<std::vector<uint8_t>> dat = base::ReadFileToBytes(dat_path);
    if (dat && engine->LoadSerialized(*dat)) {
      return LoadState::kFromCache;
    }
  }

  std::vector<std::string> lists;
  for (const std::string& id : list_ids) {
    std::string text;
    if (base::ReadFileToStringWithMaxSize(
            data_dir.Append(kListsDir).AppendASCII(id + ".txt"), &text,
            kMaxListBytes)) {
      lists.push_back(std::move(text));
    } else {
      LOG(WARNING) << "EG Shields: list file missing for " << id;
    }
  }
  if (!engine->LoadLists(lists)) {
    return LoadState::kFailed;
  }
  // Why the key goes last: a crash between the two writes leaves an old or
  // missing key, so the next start rebuilds instead of trusting a bad .dat.
  base::DeleteFile(key_path);
  if (lists.empty()) {
    base::DeleteFile(dat_path);
    return LoadState::kEmpty;
  }
  const std::vector<uint8_t> data = engine->Serialize();
  if (base::ImportantFileWriter::WriteFileAtomically(
          dat_path, base::as_string_view(base::span(data)))) {
    base::ImportantFileWriter::WriteFileAtomically(key_path, cache_key);
  }
  return LoadState::kCompiled;
}

void UseResourcesOnEngineSequence(EgAdblockEngine* engine,
                                  const base::FilePath& path) {
  std::string resources;
  if (base::ReadFileToStringWithMaxSize(path, &resources,
                                        kMaxResourcesBytes)) {
    engine->UseResources(resources);
  }
}

EgAdblockRequestResult RequestOnEngineSequence(EgAdblockEngine* engine,
                                               const GURL& url,
                                               const GURL& source_url,
                                               const std::string& request_type,
                                               bool want_csp) {
  const EgAdblockMatch match = engine->Matches(url, source_url, request_type);
  EgAdblockRequestResult result;
  result.matched = match.matched;
  result.important = match.important;
  result.redirect = match.redirect;
  if (want_csp) {
    result.csp = engine->GetCspDirectives(url, source_url, request_type);
  }
  return result;
}

EgAdblockMatch MatchOnEngineSequence(EgAdblockEngine* engine,
                                     const GURL& url,
                                     const GURL& source_url,
                                     const std::string& request_type) {
  return engine->Matches(url, source_url, request_type);
}

}  // namespace

EgAdblockRequestResult::EgAdblockRequestResult() = default;
EgAdblockRequestResult::EgAdblockRequestResult(const EgAdblockRequestResult&) =
    default;
EgAdblockRequestResult& EgAdblockRequestResult::operator=(
    const EgAdblockRequestResult&) = default;
EgAdblockRequestResult::EgAdblockRequestResult(EgAdblockRequestResult&&) =
    default;
EgAdblockRequestResult& EgAdblockRequestResult::operator=(
    EgAdblockRequestResult&&) = default;
EgAdblockRequestResult::~EgAdblockRequestResult() = default;

// static
void EgAdblockService::CreateForBrowserProcess(
    PrefService* local_state,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    ServicesPrefsGetter services_prefs_getter) {
  CHECK(!Instance());
  base::FilePath user_data_dir;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir)) {
    LOG(ERROR) << "EG Shields: no user data dir; ad blocker off";
    return;
  }
  Instance() = std::make_unique<EgAdblockService>(
      local_state, std::move(url_loader_factory),
      std::move(services_prefs_getter), user_data_dir.Append(kDataDirName));
  Instance()->Start();
}

// static
void EgAdblockService::ShutdownForBrowserProcess() {
  Instance().reset();
}

// static
EgAdblockService* EgAdblockService::Get() {
  return Instance().get();
}

EgAdblockService::EgAdblockService(
    PrefService* local_state,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    ServicesPrefsGetter services_prefs_getter,
    base::FilePath data_dir)
    : local_state_(local_state),
      data_dir_(std::move(data_dir)),
      // Why SKIP_ON_SHUTDOWN: queued work is dropped at exit, but a compile
      // or file write already running finishes first, so shutdown waits.
      engine_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})),
      engine_(new EgAdblockEngine(),
              base::OnTaskRunnerDeleter(engine_task_runner_)) {
  CHECK(local_state_);
  updater_ = std::make_unique<EgFilterListUpdater>(
      local_state_, std::move(url_loader_factory),
      std::move(services_prefs_getter), engine_task_runner_,
      data_dir_.Append(kListsDir), data_dir_.Append(kResourcesFile),
      base::BindRepeating(&EgAdblockService::OnResourcesChanged,
                          base::Unretained(this)));
}

EgAdblockService::~EgAdblockService() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Why first: the updater posts file writes to the engine sequence and
  // must stop before the engine is deleted there.
  updater_.reset();
}

void EgAdblockService::Start() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  pref_change_registrar_.Init(local_state_);
  pref_change_registrar_.Add(
      pref_names::kFilterLists,
      base::BindRepeating(&EgAdblockService::OnFilterListsChanged,
                          base::Unretained(this)));
  LoadEngine();
  updater_->Start();
}

void EgAdblockService::GetUrlCosmeticResources(
    const GURL& url,
    CosmeticResourcesCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!CosmeticQueriesReady()) {
    std::move(callback).Run(std::string());
    return;
  }
  // Why a 50 ms cap: the renderer waits on this answer synchronously; if
  // the engine sequence is busy (a long network query queue), the page gets
  // no cosmetics rather than a stall. The late engine reply is dropped.
  constexpr base::TimeDelta kCosmeticReplyTimeout = base::Milliseconds(50);
  auto reply =
      base::MakeRefCounted<EgOnceReply<std::string>>(std::move(callback));
  reply->StartTimeout(kCosmeticReplyTimeout, std::string());
  // Why Unretained: as in Match(), engine_ outlives every task posted here.
  engine_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](EgAdblockEngine* engine, const GURL& document_url) {
            return engine->UrlCosmeticResources(document_url);
          },
          base::Unretained(engine_.get()), url),
      base::BindOnce(&EgOnceReply<std::string>::Run, std::move(reply)));
}

void EgAdblockService::GetHiddenClassIdSelectors(
    std::vector<std::string> classes,
    std::vector<std::string> ids,
    std::vector<std::string> exceptions,
    SelectorsCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!CosmeticQueriesReady()) {
    std::move(callback).Run(std::vector<std::string>());
    return;
  }
  // Why Unretained: as in Match(), engine_ outlives every task posted here.
  engine_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](EgAdblockEngine* engine,
             const std::vector<std::string>& page_classes,
             const std::vector<std::string>& page_ids,
             const std::vector<std::string>& page_exceptions) {
            return engine->HiddenClassIdSelectors(page_classes, page_ids,
                                                  page_exceptions);
          },
          base::Unretained(engine_.get()), std::move(classes), std::move(ids),
          std::move(exceptions)),
      std::move(callback));
}

bool EgAdblockService::CosmeticQueriesReady() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return engine_loads_in_flight_ == 0 &&
         (load_state_ == LoadState::kFromCache ||
          load_state_ == LoadState::kCompiled);
}

void EgAdblockService::Match(const GURL& url,
                             const GURL& source_url,
                             const std::string& request_type,
                             MatchCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Why Unretained: engine_ is deleted by a task posted to the same
  // sequence after this one, so it outlives every task posted before.
  engine_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&MatchOnEngineSequence, base::Unretained(engine_.get()),
                     url, source_url, request_type),
      std::move(callback));
}

void EgAdblockService::MatchRequest(const GURL& url,
                                    const GURL& source_url,
                                    const std::string& request_type,
                                    bool want_csp,
                                    RequestCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Why Unretained: as in Match(), engine_ outlives every task posted here.
  engine_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&RequestOnEngineSequence, base::Unretained(engine_.get()),
                     url, source_url, request_type, want_csp),
      std::move(callback));
}

EgAdblockService::LoadState EgAdblockService::load_state() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return load_state_;
}

scoped_refptr<base::SequencedTaskRunner>
EgAdblockService::engine_task_runner() const {
  return engine_task_runner_;
}

// static
std::string EgAdblockService::CacheKey(
    const std::vector<FilterListEntry>& lists) {
  std::string key = kCacheKeyVersion;
  for (const FilterListEntry& list : lists) {
    if (list.enabled && !list.sha256.empty()) {
      key += "\n" + list.id + " " + list.sha256;
    }
  }
  return key;
}

void EgAdblockService::LoadEngine() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const std::vector<FilterListEntry> lists = ReadFilterLists(*local_state_);
  cache_key_ = CacheKey(lists);
  ++engine_loads_in_flight_;  // P3-08
  engine_task_runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&LoadOnEngineSequence, base::Unretained(engine_.get()),
                     data_dir_, cache_key_, DownloadedListIds(lists)),
      base::BindOnce(&EgAdblockService::OnEngineLoaded,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EgAdblockService::OnEngineLoaded(LoadState state) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  --engine_loads_in_flight_;  // P3-08
  if (state == LoadState::kFailed && load_state_ != LoadState::kNotLoaded) {
    // The previous rules stay in the engine; keep their state too.
    LOG(ERROR) << "EG Shields: engine rebuild failed; old rules kept";
    return;
  }
  load_state_ = state;
}

void EgAdblockService::OnFilterListsChanged() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Why compare keys: last_updated changes daily without new content.
  if (CacheKey(ReadFilterLists(*local_state_)) == cache_key_) {
    return;
  }
  rebuild_timer_.Start(FROM_HERE, kRebuildDelay,
                       base::BindOnce(&EgAdblockService::LoadEngine,
                                      base::Unretained(this)));
}

void EgAdblockService::OnResourcesChanged() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // P3-08: a scriptlet bundle reload counts as engine work, so cosmetic
  // queries answer at once until it is done.
  ++engine_loads_in_flight_;
  engine_task_runner_->PostTaskAndReply(
      FROM_HERE,
      base::BindOnce(&UseResourcesOnEngineSequence,
                     base::Unretained(engine_.get()),
                     data_dir_.Append(kResourcesFile)),
      base::BindOnce(&EgAdblockService::OnEngineWorkDone,
                     weak_ptr_factory_.GetWeakPtr()));
}

void EgAdblockService::OnEngineWorkDone() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  --engine_loads_in_flight_;
}

}  // namespace eg::shields
