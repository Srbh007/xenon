// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Browser side of chrome://eg-profiles (eg.mojom.ProfilesPageHandler, P2-14,
// docs/architecture.md section 5.1). Reads every profile from Chromium's
// ProfileAttributesStorage, its EgProfileMeta from Local State eg.profiles
// and the rules from eg.link_rules; pushes the whole page data again when
// any of them changes (rule W2: events, no polling). Build 6 (L16) adds the
// Google email and photo, open state and RAM of every profile; window and
// memory events are coalesced into one push (at most one per 2 s, build-6
// plan "Rules"). One handler per page.

#ifndef CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_
#define CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/eg/webui/eg_pages.mojom.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class PrefService;

namespace device_reauth {
class DeviceAuthenticator;
}  // namespace device_reauth
class ProfileManager;

namespace eg::webui {

// Limits from docs/architecture.md section 4.1 (EgProfileMeta, LinkRule).
inline constexpr size_t kMaxGroupChars = 32;
inline constexpr int kProfileIconCount = 40;
inline constexpr size_t kMaxSearchIdChars = 64;

class EgProfilesPageHandler : public eg::mojom::ProfilesPageHandler,
                              public ProfileAttributesStorage::Observer,
                              public BrowserCollectionObserver {
 public:
  // `profile_manager` and `local_state` outlive every WebUI (both belong to
  // the browser process). `current_profile_path` marks is_current.
  EgProfilesPageHandler(
      ProfileManager* profile_manager,
      PrefService* local_state,
      const base::FilePath& current_profile_path,
      mojo::PendingRemote<eg::mojom::ProfilesPage> page,
      mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> receiver);
  EgProfilesPageHandler(const EgProfilesPageHandler&) = delete;
  EgProfilesPageHandler& operator=(const EgProfilesPageHandler&) = delete;
  ~EgProfilesPageHandler() override;

  // eg::mojom::ProfilesPageHandler:
  void GetPageData(GetPageDataCallback callback) override;
  void OpenProfile(const std::string& eg_profile_id) override;
  void UpdateProfile(eg::mojom::ProfileInfoPtr info,
                     UpdateProfileCallback callback) override;
  void SetLinkRules(std::vector<eg::mojom::LinkRulePtr> rules,
                    SetLinkRulesCallback callback) override;
  void CreateTemporaryProfile(CreateTemporaryProfileCallback callback) override;
  void SetLockWithHello(const std::string& eg_profile_id,
                        bool locked,
                        SetLockWithHelloCallback callback) override;
  void OpenProfilePicker() override;
  void CloseProfile(const std::string& eg_profile_id) override;

  // ProfileAttributesStorage::Observer:
  void OnProfileAdded(const base::FilePath& profile_path) override;
  void OnProfileWasRemoved(const base::FilePath& profile_path,
                           const std::u16string& profile_name) override;
  void OnProfileNameChanged(const base::FilePath& profile_path,
                            const std::u16string& old_profile_name) override;
  void OnProfileAvatarChanged(const base::FilePath& profile_path) override;
  void OnProfileHighResAvatarLoaded(
      const base::FilePath& profile_path) override;

  // BrowserCollectionObserver: a window opened or closed changes is_open.
  void OnBrowserCreated(BrowserWindowInterface* browser) override;
  void OnBrowserClosed(BrowserWindowInterface* browser) override;

 private:
  // Watches eg::memory::EgMemoryPolicy (defined in the .cc so this header
  // does not pull in the Performance Manager).
  class MemoryWatcher;

  eg::mojom::ProfilesPageDataPtr BuildPageData() const;
  // The listed (not omitted) entry with this id, or nullptr.
  ProfileAttributesEntry* FindEntry(const std::string& eg_profile_id) const;
  bool HasProfile(const std::string& eg_profile_id) const {
    return FindEntry(eg_profile_id) != nullptr;
  }
  // Sends the whole page data; the page replaces what it shows.
  void NotifyPage();
  // Coalesces window and memory events into one NotifyPage().
  void ScheduleNotify();
  // The cached 64 px avatar data URL of the profile at `path`.
  const std::string& AvatarDataUrl(const base::FilePath& path) const;
  void OnUnlockAuthenticated(const std::string& eg_profile_id,
                             SetLockWithHelloCallback callback,
                             bool success);
  // Writes EgProfileMeta.lock_with_hello of the profile at `path`.
  bool WriteLock(const std::string& eg_profile_id,
                 const base::FilePath& path,
                 bool locked);

  const raw_ptr<ProfileManager> profile_manager_;
  const raw_ptr<ProfileAttributesStorage> storage_;
  const raw_ptr<PrefService> local_state_;
  const base::FilePath current_profile_path_;
  // eg::profile_lock::CanLock() once per page: whether this PC has a Windows
  // sign-in the lock prompt can check. Why cached: it reads system state and
  // the page data is rebuilt on every change.
  const bool can_lock_;
  PrefChangeRegistrar pref_registrar_;
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      storage_observation_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_observation_{this};
  std::unique_ptr<MemoryWatcher> memory_watcher_;
  base::OneShotTimer notify_timer_;
  // Why a cache: encoding a PNG per profile on every push is wasted work;
  // an entry is dropped when that profile's avatar changes.
  mutable std::map<base::FilePath, std::string> avatar_cache_;
  mojo::Remote<eg::mojom::ProfilesPage> page_;
  mojo::Receiver<eg::mojom::ProfilesPageHandler> receiver_;
  // Set while the turn-off prompt is on screen; one prompt at a time.
  std::unique_ptr<device_reauth::DeviceAuthenticator> unlock_authenticator_;
  base::WeakPtrFactory<EgProfilesPageHandler> weak_factory_{this};
};

}  // namespace eg::webui

#endif  // CHROME_BROWSER_EG_WEBUI_PROFILES_EG_PROFILES_PAGE_HANDLER_H_
