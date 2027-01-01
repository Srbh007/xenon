// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_unlock.h"

#include <windows.h>

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/device_reauth/chrome_device_authenticator_factory.h"
#include "chrome/browser/eg/profile_lock/eg_profile_lock.h"
#include "chrome/browser/password_manager/password_manager_util_win.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "components/device_reauth/device_authenticator.h"
#include "components/device_reauth/device_reauth_metrics_util.h"
#include "components/prefs/pref_service.h"
#include "ui/aura/window.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/desktop_aura/desktop_window_tree_host_win.h"

namespace eg::profile_lock {

namespace {

// One prompt in progress, keyed by profile folder in Pending().
struct PendingUnlock {
  std::unique_ptr<ScopedProfileKeepAlive> keep_alive;
  // Set only for the Windows Hello path; kept alive until it answers.
  std::unique_ptr<device_reauth::DeviceAuthenticator> authenticator;
  base::OnceCallback<void(Profile*)> done;
};

std::map<base::FilePath, PendingUnlock>& Pending() {
  static base::NoDestructor<std::map<base::FilePath, PendingUnlock>> pending;
  return *pending;
}

// The text in the Windows prompt. Why English only for now: EG has no string
// table of its own yet; the caption is Chromium's product name.
std::u16string PromptMessage(const Profile* profile) {
  std::u16string name;
  const ProfileAttributesEntry* const entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  if (entry) {
    name = entry->GetName();
  }
  return name.empty()
             ? std::u16string(u"Unlock this profile")
             : base::ReplaceStringPlaceholders(u"Unlock the profile \"$1\"",
                                               {name}, nullptr);
}

// Ends the prompt for `profile_path`: grants the unlock and hands the profile
// back, or hands back nullptr. The keep-alive is dropped only after `done`
// ran, so on success the new window already holds the profile.
void Finish(const base::FilePath& profile_path, bool success) {
  auto it = Pending().find(profile_path);
  if (it == Pending().end()) {
    return;
  }
  PendingUnlock pending = std::move(it->second);
  Pending().erase(it);
  Profile* const profile =
      g_browser_process->profile_manager()->GetProfileByPath(profile_path);
  if (!success || !profile) {
    LOG(WARNING) << "EG profile lock: unlock not passed for "
                 << profile_path.BaseName();
    std::move(pending.done).Run(nullptr);
    return;
  }
  GrantUnlockOnce(profile_path);
  std::move(pending.done).Run(profile);
}

// Why post: an authenticator may answer synchronously, and Finish() destroys
// it; posting never deletes it from inside its own call.
void PostFinish(const base::FilePath& profile_path, bool success) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&Finish, profile_path, success));
}

// The Xenon window in front (the profile picker when the user just clicked a
// profile there), to own the credential prompt. nullptr when the front
// window isn't ours.
gfx::NativeWindow FindOwnerWindow() {
  HWND hwnd = ::GetForegroundWindow();
  return hwnd ? views::DesktopWindowTreeHostWin::GetContentWindowForHWND(hwnd)
              : gfx::NativeWindow();
}

}  // namespace

void RequestUnlock(Profile* profile, base::OnceCallback<void(Profile*)> done) {
  CHECK(profile);
  const base::FilePath path = profile->GetPath();
  if (Pending().contains(path)) {
    // Why nullptr: the first prompt is still on screen and will open the
    // window; a second prompt would only stack another dialog.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(done), nullptr));
    return;
  }

  const std::u16string message = PromptMessage(profile);
  PendingUnlock& pending = Pending()[path];
  // Why kProfilePickerView: the prompt stands in for the picker's choice; the
  // profile must stay loaded until the window opens or the user gives up.
  pending.keep_alive = std::make_unique<ScopedProfileKeepAlive>(
      profile, ProfileKeepAliveOrigin::kProfilePickerView);
  pending.done = std::move(done);

  if (GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser()) {
    // Why a zero validity period: every first window of a locked profile asks;
    // an earlier password-manager re-auth must not unlock it.
    pending.authenticator = ChromeDeviceAuthenticatorFactory::GetForProfile(
        profile, device_reauth::DeviceAuthParams(
                     base::TimeDelta(),
                     device_reauth::DeviceAuthSource::kDeviceLockPage));
    pending.authenticator->AuthenticateWithMessage(
        message, base::BindOnce(&PostFinish, path));
    return;
  }

  // No browser window yet (startup, profile picker only): the authenticator
  // above needs one, so ask through the credential prompt it falls back to,
  // owned by the picker. Why on this thread: that is how Chromium runs it,
  // so the prompt stays attached to our window.
  const gfx::NativeWindow owner = FindOwnerWindow();
  if (!owner) {
    LOG(WARNING) << "EG profile lock: no window to own the unlock prompt";
    ProfilePicker::Show(ProfilePicker::Params::FromEntryPoint(
        ProfilePicker::EntryPoint::kProfileLocked));
    PostFinish(path, false);
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&password_manager_util_win::AuthenticateUser, owner,
                     message, g_browser_process->local_state()),
      base::BindOnce(&Finish, path));
}

}  // namespace eg::profile_lock
