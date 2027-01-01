// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// EgAdblockService (P3-04): the one ad-block engine of the browser process,
// shared by every profile (as Brave's AdBlockService). It loads the compiled
// engine from <user data>/EgShields/engine.dat when the enabled lists in
// Local State eg.filters.lists still match, so startup does not reparse the
// lists; otherwise it compiles the downloaded list files and writes a new
// .dat. EgFilterListUpdater keeps the files fresh. All engine work runs on
// one background sequence, never on the UI thread.
//
// The URLLoaderFactory proxy (P3-06, net/eg_shields_url_loader_factory.h)
// asks MatchRequest() about each request and blocks, redirects or adds CSP.

#ifndef CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_SERVICE_H_
#define CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_SERVICE_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "chrome/browser/eg/shields/eg_filter_list_updater.h"
#include "components/prefs/pref_change_registrar.h"

class GURL;
class PrefService;

namespace network {
class SharedURLLoaderFactory;
}  // namespace network

namespace eg::shields {

class EgAdblockEngine;
struct EgAdblockMatch;

// P3-06: the engine's answer for one request, in plain types so code outside
// //chrome/browser/eg/shields (the request proxy) need not include the
// engine header and its Rust bridge.
struct EgAdblockRequestResult {
  EgAdblockRequestResult();
  EgAdblockRequestResult(const EgAdblockRequestResult&);
  EgAdblockRequestResult& operator=(const EgAdblockRequestResult&);
  EgAdblockRequestResult(EgAdblockRequestResult&&);
  EgAdblockRequestResult& operator=(EgAdblockRequestResult&&);
  ~EgAdblockRequestResult();

  // A blocking rule matched (and no exception, unless it is $important).
  bool matched = false;
  // The matching rule has $important.
  bool important = false;
  // data: URL of the $redirect resource to serve instead, if any.
  std::optional<std::string> redirect;
  // $csp directives for a document request; empty when none or not asked.
  std::string csp;
};

class EgAdblockService {
 public:
  using ServicesPrefsGetter = EgFilterListUpdater::ServicesPrefsGetter;
  using MatchCallback = base::OnceCallback<void(EgAdblockMatch)>;
  using RequestCallback = base::OnceCallback<void(EgAdblockRequestResult)>;

  // How the last engine load went.
  enum class LoadState {
    kNotLoaded,
    kEmpty,      // no downloaded list yet: matches nothing
    kFromCache,  // engine.dat reused
    kCompiled,   // lists compiled, engine.dat written
    kFailed,     // engine build failed: the previous rules stay
  };

  // Called by BrowserProcessImpl once Local State and the system network
  // context exist, and at teardown before they go away.
  static void CreateForBrowserProcess(
      PrefService* local_state,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      ServicesPrefsGetter services_prefs_getter);
  static void ShutdownForBrowserProcess();
  // Null before CreateForBrowserProcess() and after shutdown.
  static EgAdblockService* Get();

  // `data_dir` holds engine.dat, engine.key, resources.json and lists/.
  EgAdblockService(
      PrefService* local_state,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      ServicesPrefsGetter services_prefs_getter,
      base::FilePath data_dir);
  EgAdblockService(const EgAdblockService&) = delete;
  EgAdblockService& operator=(const EgAdblockService&) = delete;
  ~EgAdblockService();

  // Loads the engine and starts the list updater.
  void Start();

  // P3-08: cosmetic resources for a document at `url` (the engine's
  // UrlCosmeticResources() JSON). While the engine is not loaded or a
  // (re)load is queued, `callback` runs at once with "" so a renderer
  // waiting on it never waits behind a list compile. Otherwise `callback`
  // runs on this (UI) sequence after the engine query.
  using CosmeticResourcesCallback = base::OnceCallback<void(std::string)>;
  void GetUrlCosmeticResources(const GURL& url,
                               CosmeticResourcesCallback callback);
  // P3-08: generic class and id hide selectors for one batch of a page's
  // classes and ids; empty at once while the engine is loading, as above.
  // `callback` runs on this (UI) sequence.
  using SelectorsCallback =
      base::OnceCallback<void(std::vector<std::string>)>;
  void GetHiddenClassIdSelectors(std::vector<std::string> classes,
                                 std::vector<std::string> ids,
                                 std::vector<std::string> exceptions,
                                 SelectorsCallback callback);
  // P3-08: rules are loaded and no (re)load is queued on the engine.
  bool CosmeticQueriesReady() const;

  // Asks the engine about one request; `callback` runs on this (UI)
  // sequence. Before the first load finishes the answer is "not matched".
  void Match(const GURL& url,
             const GURL& source_url,
             const std::string& request_type,
             MatchCallback callback);

  // P3-06: Match() for the request proxy. `source_url` is the top-level
  // site; with `want_csp` (documents only) the $csp directives come too.
  // The engine runs on its own sequence; `callback` runs on this (UI) one.
  void MatchRequest(const GURL& url,
                    const GURL& source_url,
                    const std::string& request_type,
                    bool want_csp,
                    RequestCallback callback);

  LoadState load_state() const;
  // The engine's sequence, for P3-06 work that must run next to it.
  scoped_refptr<base::SequencedTaskRunner> engine_task_runner() const;

  // Names the enabled, downloaded lists and their sha256; engine.dat is
  // reused only while engine.key holds the same text. Public for tests.
  static std::string CacheKey(const std::vector<FilterListEntry>& lists);

 private:
  void LoadEngine();
  void OnEngineLoaded(LoadState state);
  void OnFilterListsChanged();
  void OnResourcesChanged();
  // P3-08: a resources reload finished on the engine sequence.
  void OnEngineWorkDone();

  raw_ptr<PrefService> local_state_;
  const base::FilePath data_dir_;
  scoped_refptr<base::SequencedTaskRunner> engine_task_runner_;
  std::unique_ptr<EgAdblockEngine, base::OnTaskRunnerDeleter> engine_;
  std::unique_ptr<EgFilterListUpdater> updater_;
  PrefChangeRegistrar pref_change_registrar_;
  // Why: the updater changes several lists in a row; build once.
  base::OneShotTimer rebuild_timer_;
  std::string cache_key_;
  LoadState load_state_ = LoadState::kNotLoaded;
  // P3-08: engine loads posted and not yet answered; cosmetic queries answer
  // at once while any is pending.
  int engine_loads_in_flight_ = 0;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<EgAdblockService> weak_ptr_factory_{this};
};

}  // namespace eg::shields

#endif  // CHROME_BROWSER_EG_SHIELDS_EG_ADBLOCK_SERVICE_H_
