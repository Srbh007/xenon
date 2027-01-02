// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Google account of a profile (B6-D10, R2): without Chrome sign-in
// or API keys, reads the profile's Google account name, email and photo from
// https://accounts.google.com/ListAccounts with the profile's own cookies and
// keeps them in EgProfileMeta; sets the photo as the profile avatar unless
// the user picked one. One service per regular profile; none for incognito,
// guest, system or temporary profiles.
//
// Requests: only while eg.google_account.enabled is on and the profile has a
// Google session cookie; after a sign-in (a session cookie is added, 5 s
// debounce), at start when the last check is over a day old, and when the
// setting is turned on. No polling.

#ifndef CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_H_
#define CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_H_

#include <stddef.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/cookies/canonical_cookie.h"
#include "services/network/public/mojom/cookie_manager.mojom.h"

class PrefService;
class Profile;
class SkBitmap;

namespace network {
class SimpleURLLoader;
}  // namespace network

namespace eg::google_account {

class EgGoogleAccountService : public KeyedService,
                               public network::mojom::CookieChangeListener,
                               public ProfileAttributesStorage::Observer {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // The email, name or photo URL in EgProfileMeta changed.
    virtual void OnGoogleAccountChanged() {}

   protected:
    ~Observer() override;
  };

  explicit EgGoogleAccountService(Profile* profile);
  EgGoogleAccountService(const EgGoogleAccountService&) = delete;
  EgGoogleAccountService& operator=(const EgGoogleAccountService&) = delete;
  ~EgGoogleAccountService() override;

  // The service of `profile`, or nullptr (incognito, guest, system,
  // temporary profiles).
  static EgGoogleAccountService* Get(Profile* profile);

  // Reads ListAccounts now if the setting is on and a session cookie exists
  // (checks the cookies first when not known yet).
  void RefreshNow();

  // True once the cookie check found a Google session cookie. False while
  // unknown; see WhenSessionKnown().
  bool HasGoogleSession() const;
  // Runs `done` once the first cookie check finished (at once when it has).
  void WhenSessionKnown(base::OnceClosure done);

  // B6-D11: an imported profile with an email, no Google session cookie and
  // no sign-in tab opened yet. False while the cookie check is pending.
  bool ShouldPromptSignIn() const;
  // Stores signin_prompted = true: the tab never opens again.
  void MarkSignInPrompted();
  // The sign-in tab URL for this profile's email (BuildServiceLoginUrl), or
  // "".
  std::string GetSignInUrl() const;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  // KeyedService:
  void Shutdown() override;

 private:
  // The avatar fields Chromium shows from; a change we did not make marks
  // the avatar as the user's (B6-D10).
  struct AvatarState {
    bool operator==(const AvatarState&) const = default;
    size_t icon_index = 0;
    bool using_default = true;
    bool using_custom = false;
    // No GAIA flag: IsUsingGAIAPicture() is partly computed (it can flip
    // when a GAIA file loads), which would look like a user change.
  };

  enum class AfterCookieCheck {
    kNothing,
    // Refresh if there is a session and the last check is over a day old.
    kRefreshIfStale,
    // Refresh if there is a session.
    kRefreshIfSession,
  };

  // network::mojom::CookieChangeListener:
  void OnCookieChange(const net::CookieChangeInfo& change) override;

  // ProfileAttributesStorage::Observer:
  void OnProfileAvatarChanged(const base::FilePath& profile_path) override;
  void OnProfileHighResAvatarLoaded(
      const base::FilePath& profile_path) override;

  bool IsEnabled() const;
  void OnEnabledChanged();
  void StartListening();
  void StopListening();
  void OnCookieListenerDisconnected();
  void CheckSessionCookies(AfterCookieCheck after);
  void OnSessionCookies(AfterCookieCheck after,
                        const net::CookieAccessResultList& cookies,
                        const net::CookieAccessResultList& excluded);
  void StartListAccounts();
  void OnListAccountsDone(std::optional<std::string> body);
  void StartPhotoDownload(const std::string& photo_url);
  void OnPhotoDownloaded(const std::string& photo_url,
                         std::optional<std::string> body);
  void OnPhotoDecoded(const std::string& photo_url, const SkBitmap& bitmap);
  void CheckAvatarChange(const base::FilePath& profile_path);
  std::optional<AvatarState> ReadAvatarState() const;
  std::string GetEgProfileId() const;
  PrefService* GetLocalState() const;
  void NotifyChanged();

  const raw_ptr<Profile> profile_;
  const base::FilePath profile_path_;
  PrefChangeRegistrar pref_registrar_;
  mojo::Receiver<network::mojom::CookieChangeListener> cookie_receiver_{this};
  base::ScopedObservation<ProfileAttributesStorage,
                          ProfileAttributesStorage::Observer>
      storage_observation_{this};
  // The 5 s debounce after a sign-in.
  base::OneShotTimer refresh_timer_;
  std::unique_ptr<network::SimpleURLLoader> list_loader_;
  std::unique_ptr<network::SimpleURLLoader> photo_loader_;
  std::optional<bool> has_session_;
  bool cookie_check_running_ = false;
  std::vector<base::OnceClosure> session_waiters_;
  std::optional<AvatarState> last_avatar_state_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<EgGoogleAccountService> weak_factory_{this};
};

}  // namespace eg::google_account

#endif  // CHROME_BROWSER_EG_GOOGLE_ACCOUNT_EG_GOOGLE_ACCOUNT_SERVICE_H_
