// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_lock.h"

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profile_lock/eg_profile_lock_meta.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::profile_lock {

namespace {

// When the user last passed the prompt, per profile folder. UI thread only.
std::map<base::FilePath, base::TimeTicks>& UnlockGrants() {
  static base::NoDestructor<std::map<base::FilePath, base::TimeTicks>> grants;
  return *grants;
}

// Uses up a grant as soon as the first window of its profile exists, so a
// window closed right away does not leave the profile open for the rest of
// kUnlockGrantLifetime. Observes only while a grant exists.
class GrantWatcher : public BrowserCollectionObserver {
 public:
  static GrantWatcher& Get() {
    static base::NoDestructor<GrantWatcher> watcher;
    return *watcher;
  }

  void StartIfNeeded() {
    if (!observation_.IsObserving()) {
      observation_.Observe(GlobalBrowserCollection::GetInstance());
    }
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    Profile* const profile = browser ? browser->GetProfile() : nullptr;
    if (!profile) {
      return;
    }
    // Why post: other observers of this creation (the profile's own browser
    // collection among them) run after us; the grant must hold until the
    // window counts as open.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&GrantWatcher::EndGrant, base::Unretained(this),
                       profile->GetOriginalProfile()->GetPath()));
  }

 private:
  friend class base::NoDestructor<GrantWatcher>;
  GrantWatcher() = default;

  void EndGrant(const base::FilePath& profile_path);

  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      observation_{this};
};

UnlockPrompt& Prompt() {
  static base::NoDestructor<UnlockPrompt> prompt;
  return *prompt;
}

void GrantWatcher::EndGrant(const base::FilePath& profile_path) {
  UnlockGrants().erase(profile_path);
  if (UnlockGrants().empty()) {
    observation_.Reset();
  }
}

// One prompt on screen, keyed by profile folder in Pending().
struct PendingUnlock {
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive;
  base::OnceCallback<void(Profile*)> done;
};

std::map<base::FilePath, PendingUnlock>& Pending() {
  static base::NoDestructor<std::map<base::FilePath, PendingUnlock>> pending;
  return *pending;
}

// The eg_profile_id of a regular profile, or empty. Why regular only: guest,
// incognito and the system profile have no EgProfileMeta and are never
// locked.
std::string GetEgProfileId(const Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || profile->IsGuestSession() ||
      profile->IsSystemProfile() || !g_browser_process ||
      !g_browser_process->profile_manager()) {
    return std::string();
  }
  const ProfileAttributesEntry* const entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  return entry ? entry->GetEgProfileId() : std::string();
}

bool HasBrowsers(Profile* profile) {
  ProfileBrowserCollection* const collection =
      profile ? ProfileBrowserCollection::GetForProfile(profile) : nullptr;
  return collection && !collection->IsEmpty();
}

// Ends the prompt for `profile_path`. On success grants the unlock and hands
// the profile back; otherwise hands back nullptr. Either way the keep-alive
// goes when this returns: after a cancel nothing else holds the locked
// profile, so it unloads instead of staying in memory; after a pass the new
// window already holds it.
void Finish(const base::FilePath& profile_path, bool passed) {
  auto it = Pending().find(profile_path);
  if (it == Pending().end()) {
    return;
  }
  PendingUnlock pending = std::move(it->second);
  Pending().erase(it);
  Profile* const profile =
      g_browser_process->profile_manager()->GetProfileByPath(profile_path);
  if (!passed || !profile) {
    LOG(WARNING) << "EG profile lock: unlock not passed for "
                 << profile_path.BaseName();
    std::move(pending.done).Run(nullptr);
    return;
  }
  UnlockGrants()[profile_path] = base::TimeTicks::Now();
  GrantWatcher::Get().StartIfNeeded();
  std::move(pending.done).Run(profile);
}

// Why post: a prompt may answer synchronously; posting keeps `done` from
// running inside the caller's own stack frame.
void PostFinish(const base::FilePath& profile_path, bool passed) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&Finish, profile_path, passed));
}

}  // namespace

bool IsLockedWithHello(const Profile* profile) {
  const std::string id = GetEgProfileId(profile);
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (id.empty() || !local_state) {
    return false;
  }
  return IsLockedInMeta(local_state->GetDict(pref_names::kProfiles), id);
}

bool SetLockedWithHello(const Profile* profile, bool locked) {
  const std::string id = GetEgProfileId(profile);
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  if (id.empty() || !local_state) {
    return false;
  }
  ScopedDictPrefUpdate update(local_state, pref_names::kProfiles);
  SetLockedInMeta(update.Get(), id, locked);
  return true;
}

bool HasOpenWindow(Profile* profile) {
  if (!profile) {
    return false;
  }
  // Why the incognito profile too: an open incognito window of this profile
  // means the user already unlocked it in this session.
  return HasBrowsers(profile) ||
         HasBrowsers(profile->GetPrimaryOTRProfile(/*create_if_needed=*/false));
}

bool ShouldAskToUnlock(Profile* profile) {
  if (!profile || !IsLockedWithHello(profile)) {
    return false;
  }
  const bool has_window = HasOpenWindow(profile);
  auto grant = UnlockGrants().find(profile->GetPath());
  bool recently_unlocked = false;
  if (grant != UnlockGrants().end()) {
    recently_unlocked =
        IsUnlockGrantFresh(grant->second, base::TimeTicks::Now());
    // Why drop it once a window is open or it went stale: the grant was for
    // that first window only; closing the window and opening again asks.
    if (has_window || !recently_unlocked) {
      UnlockGrants().erase(grant);
    }
  }
  return MustAskToUnlock(/*locked=*/true, has_window, recently_unlocked);
}

bool BlocksWindowCreation(Profile* profile) {
  return profile && ShouldAskToUnlock(profile->GetOriginalProfile());
}

void SetUnlockPrompt(UnlockPrompt prompt) {
  Prompt() = std::move(prompt);
}

void RequestUnlock(Profile* profile, base::OnceCallback<void(Profile*)> done) {
  CHECK(profile);
  const base::FilePath path = profile->GetPath();
  if (Pending().contains(path)) {
    // Why nullptr: the first prompt is still on screen and opens the window
    // when passed; a second prompt would only stack another dialog.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(done), nullptr));
    return;
  }
  PendingUnlock& pending = Pending()[path];
  // Why kProfilePickerView: the prompt stands in for the picker's choice; the
  // profile must stay loaded until the window opens or the user gives up.
  pending.keep_alive = std::make_unique<ScopedProfileKeepAlive>(
      profile, ProfileKeepAliveOrigin::kProfilePickerView);
  pending.done = std::move(done);
  if (Prompt().is_null()) {
    // Why fail closed: without a prompt the lock could not be checked.
    LOG(ERROR) << "EG profile lock: no unlock prompt installed";
    PostFinish(path, false);
    return;
  }
  Prompt().Run(profile, base::BindOnce(&PostFinish, path));
}

}  // namespace eg::profile_lock
