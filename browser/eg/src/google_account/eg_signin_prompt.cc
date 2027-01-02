// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_signin_prompt.h"

#include <string>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/eg/google_account/eg_google_account_service.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "content/public/browser/browser_thread.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace eg::google_account {

namespace {

void OpenSignInTabIfNeeded(base::WeakPtr<Profile> weak_profile) {
  Profile* const profile = weak_profile.get();
  if (!profile) {
    return;
  }
  EgGoogleAccountService* const service = EgGoogleAccountService::Get(profile);
  if (!service || !service->ShouldPromptSignIn()) {
    return;
  }
  const GURL url(service->GetSignInUrl());
  if (!url.is_valid()) {
    return;
  }
  ProfileBrowserCollection* const collection =
      ProfileBrowserCollection::GetForProfile(profile);
  BrowserWindowInterface* const browser =
      collection ? collection->FindTabbedBrowser() : nullptr;
  if (!browser) {
    // The window closed meanwhile; the next window of the profile asks again.
    return;
  }
  // Why first: never twice, also if the tab fails (B6-D11).
  service->MarkSignInPrompted();
  NavigateParams params(browser, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  Navigate(&params);
}

// Sends every new browser window to MaybeShowSignInPrompt().
class SignInPromptWatcher : public BrowserCollectionObserver {
 public:
  static SignInPromptWatcher& Get() {
    static base::NoDestructor<SignInPromptWatcher> watcher;
    return *watcher;
  }

  void Start() {
    if (app_terminating_ || observation_.IsObserving()) {
      return;
    }
    GlobalBrowserCollection* const collection =
        GlobalBrowserCollection::GetInstance();
    if (!collection) {
      return;
    }
    if (!terminating_subscription_) {
      terminating_subscription_ = browser_shutdown::AddAppTerminatingCallback(
          base::BindOnce(&SignInPromptWatcher::OnAppTerminating,
                         base::Unretained(this)));
    }
    observation_.Observe(collection);
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    Profile* const profile = browser ? browser->GetProfile() : nullptr;
    if (!profile) {
      return;
    }
    // Why post: the window is still being set up while observers run; the
    // tab goes in once it is in the profile's browser collection.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SignInPromptWatcher::OnBrowserReady,
                                  weak_factory_.GetWeakPtr(),
                                  profile->GetWeakPtr()));
  }

 private:
  friend class base::NoDestructor<SignInPromptWatcher>;
  SignInPromptWatcher() = default;

  void OnBrowserReady(base::WeakPtr<Profile> weak_profile) {
    Profile* const profile = weak_profile.get();
    if (!profile) {
      return;
    }
    ProfileBrowserCollection* const collection =
        ProfileBrowserCollection::GetForProfile(profile);
    MaybeShowSignInPrompt(collection ? collection->FindTabbedBrowser()
                                     : nullptr);
  }

  // Why: the browser collection goes away during shutdown, before this
  // never-destroyed watcher.
  void OnAppTerminating() {
    app_terminating_ = true;
    observation_.Reset();
  }

  bool app_terminating_ = false;
  base::CallbackListSubscription terminating_subscription_;
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      observation_{this};
  base::WeakPtrFactory<SignInPromptWatcher> weak_factory_{this};
};

}  // namespace

void MaybeShowSignInPrompt(BrowserWindowInterface* browser) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  Profile* const profile = browser->GetProfile();
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  EgGoogleAccountService* const service = EgGoogleAccountService::Get(profile);
  if (!service) {
    return;
  }
  service->WhenSessionKnown(
      base::BindOnce(&OpenSignInTabIfNeeded, profile->GetWeakPtr()));
}

void StartSignInPromptWatcher() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  SignInPromptWatcher::Get().Start();
}

}  // namespace eg::google_account
