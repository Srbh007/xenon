// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-newtab handler (B6-D6..D9, R1). One GetPageData() on load
// builds everything the page shows (W2); after that the page only gets
// OnPageDataChanged() pushes, at most one per 2 s, and none while the tab is
// hidden (one push when it is shown again, if something changed).
//
// What pushes:
//  - eg.ntp.shortcuts changed (this profile's prefs)
//  - TopSites changed or loaded (most visited, blocked URLs)
//  - a profile's name or avatar changed, a profile was added or removed
//  - Local State eg.profiles changed (colour, Google email and name)
//  - the default search engine changed
//  - a browser window opened or closed (the open-profiles list)
//  - a new memory snapshot (at most every 10 s) and 2 s after FreeMemoryNow
// UI thread only.

#ifndef CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_PAGE_HANDLER_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/top_sites.h"
#include "components/history/core/browser/top_sites_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_service_observer.h"
#include "content/public/browser/web_contents_observer.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class BrowserWindowInterface;
class LocationBar;
class PrefService;
class Profile;
class ProfileManager;

namespace content {
class WebContents;
}  // namespace content

namespace eg::webui {

class EgNewTabPageHandler : public eg::mojom::NewTabPageHandler,
                            public content::WebContentsObserver,
                            public history::TopSitesObserver,
                            public ProfileAttributesStorage::Observer,
                            public TemplateURLServiceObserver,
                            public BrowserCollectionObserver,
                            public eg::memory::EgMemoryPolicy::Observer {
 public:
  EgNewTabPageHandler(
      Profile* profile,
      ProfileManager* profile_manager,
      PrefService* local_state,
      content::WebContents* web_contents,
      mojo::PendingRemote<eg::mojom::NewTabPage> page,
      mojo::PendingReceiver<eg::mojom::NewTabPageHandler> receiver);
  EgNewTabPageHandler(const EgNewTabPageHandler&) = delete;
  EgNewTabPageHandler& operator=(const EgNewTabPageHandler&) = delete;
  ~EgNewTabPageHandler() override;

  // eg::mojom::NewTabPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void AddShortcut(const std::string& title,
                   const std::string& url,
                   AddShortcutCallback callback) override;
  void UpdateShortcut(const std::string& old_url,
                      const std::string& title,
                      const std::string& url,
                      UpdateShortcutCallback callback) override;
  void RemoveShortcut(const std::string& url,
                      RemoveShortcutCallback callback) override;
  void MoveShortcut(const std::string& url,
                    uint32_t new_index,
                    MoveShortcutCallback callback) override;
  void RemoveMostVisited(const std::string& url) override;
  void UndoRemoveMostVisited(const std::string& url) override;
  void SetSearchEngine(const std::string& engine_id,
                       SetSearchEngineCallback callback) override;
  void FocusOmnibox(const std::string& text) override;
  void FreeMemoryNow(FreeMemoryNowCallback callback) override;
  void OpenProfilePicker() override;
  void OpenProfile(const std::string& eg_profile_id) override;

  // content::WebContentsObserver:
  void OnVisibilityChanged(content::Visibility visibility) override;

  // history::TopSitesObserver:
  void TopSitesLoaded(history::TopSites* top_sites) override;
  void TopSitesChanged(history::TopSites* top_sites,
                       ChangeReason change_reason) override;

  // ProfileAttributesStorage::Observer:
  void OnProfileAdded(const base::FilePath& profile_path) override;
  void OnProfileWasRemoved(const base::FilePath& profile_path,
                           const std::u16string& profile_name) override;
  void OnProfileNameChanged(const base::FilePath& profile_path,
                            const std::u16string& old_profile_name) override;
  void OnProfileAvatarChanged(const base::FilePath& profile_path) override;
  void OnProfileHighResAvatarLoaded(
      const base::FilePath& profile_path) override;

  // TemplateURLServiceObserver:
  void OnTemplateURLServiceChanged() override;
  void OnTemplateURLServiceShuttingDown() override;

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

  // eg::memory::EgMemoryPolicy::Observer:
  void OnMemorySnapshotUpdated(
      const eg::memory::EgMemorySnapshot& snapshot) override;

 private:
  eg::mojom::NewTabPageDataPtr BuildPageData();
  eg::mojom::NtpProfilePtr BuildProfile(Profile* profile);
  void FillMemory(eg::mojom::NewTabPageData& data);
  void FillEngines(eg::mojom::NewTabPageData& data) const;
  std::vector<eg::mojom::NtpTilePtr> BuildMostVisited(
      const base::ListValue& shortcuts) const;
  // The cached PNG data URL of a profile's avatar (64 px); encoding is
  // skipped on every push where the avatar did not change.
  const std::string& AvatarDataUrl(const base::FilePath& profile_path);

  // True when eg.ntp.shortcuts is registered for this profile.
  bool HasShortcutsPref() const;
  // A copy of this profile's shortcuts pref (empty when not registered).
  base::ListValue ReadShortcutsPref() const;
  // Writes `list` to eg.ntp.shortcuts; the pref observer then pushes.
  void WriteShortcuts(base::ListValue list);

  // Asks TopSites for fresh most visited URLs; pushes when they arrive.
  void FetchMostVisited();
  void OnMostVisited(const history::MostVisitedURLList& urls);
  // Marks most visited ready and answers the waiting GetPageData() calls
  // (first TopSites answer, or kMostVisitedWait without one).
  void AnswerPendingPageData();

  // Observes the live memory policy (it may start after the page opened,
  // or be replaced); the old one is never touched.
  void ObserveMemoryPolicy();

  // Coalescing: at most one push per kPushInterval, none while hidden.
  void RequestPush();
  void PushNow();

  LocationBar* GetLocationBar();
  void OnAppTerminating();

  const raw_ptr<Profile> profile_;
  const raw_ptr<ProfileManager> profile_manager_;
  const raw_ptr<PrefService> local_state_;
  mojo::Remote<eg::mojom::NewTabPage> page_;
  mojo::Receiver<eg::mojom::NewTabPageHandler> receiver_;

  scoped_refptr<history::TopSites> top_sites_;
  history::MostVisitedURLList most_visited_;
  bool most_visited_ready_ = false;
  // GetPageData() calls that arrived before TopSites answered once.
  std::vector<GetPageDataCallback> pending_page_data_;

  std::map<base::FilePath, std::string> avatar_cache_;

  bool visible_ = true;
  bool push_pending_ = false;
  base::TimeTicks last_push_;
  base::TimeTicks last_memory_push_;
  base::OneShotTimer push_timer_;
  base::OneShotTimer after_free_timer_;
  base::OneShotTimer most_visited_timer_;
  base::TimeTicks last_free_;

  PrefChangeRegistrar profile_pref_registrar_;
  PrefChangeRegistrar local_state_registrar_;
  base::ScopedObservation<history::TopSites, history::TopSitesObserver>
      top_sites_observation_{this};
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      storage_observation_{this};
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      template_url_observation_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_observation_{this};
  base::CallbackListSubscription terminating_subscription_;
  // The policy observed; only compared with EgMemoryPolicy::Get() before
  // use, because it lives in the Performance Manager graph and may go away.
  raw_ptr<eg::memory::EgMemoryPolicy, DisableDanglingPtrDetection>
      observed_policy_ = nullptr;

  base::WeakPtrFactory<EgNewTabPageHandler> weak_factory_{this};
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_NEWTAB_EG_NEWTAB_PAGE_HANDLER_H_
