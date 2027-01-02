// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profile_lock/eg_profile_unlock.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/device_reauth/chrome_device_authenticator_factory.h"
#include "chrome/browser/eg/profile_lock/eg_profile_lock.h"
#include "chrome/browser/password_manager/password_manager_util_win.h"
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
#include "ui/views/widget/widget.h"

namespace eg::profile_lock {

namespace {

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
                                               name, /*offset=*/nullptr);
}

// Asks through the credential prompt owned by the profile picker. Why look
// the picker up here, inside the posted task, and not earlier: the picker may
// have closed in between, and a stored window could be gone. Why on this
// thread: that is how Chromium runs this prompt, so it stays attached to our
// window.
bool AuthenticateOverPicker(const std::u16string& message) {
  views::Widget* const widget = ProfilePicker::GetWidget();
  const gfx::NativeWindow picker =
      widget ? widget->GetNativeWindow() : gfx::NativeWindow();
  if (!picker) {
    LOG(WARNING) << "EG profile lock: the profile picker closed before the "
                    "unlock prompt";
    return false;
  }
  return password_manager_util_win::AuthenticateUser(
      picker, message, g_browser_process->local_state());
}

// Runs the authenticator's answer on a fresh task, and deletes the
// authenticator there too, never inside its own call.
void OnHelloAnswered(std::unique_ptr<device_reauth::DeviceAuthenticator> auth,
                     base::OnceCallback<void(bool)> done,
                     bool passed) {
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                             std::move(auth));
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(done), passed));
}

void ShowWindowsPrompt(Profile* profile, base::OnceCallback<void(bool)> done) {
  const std::u16string message = PromptMessage(profile);

  // The picker is where the user just picked the profile: the prompt belongs
  // on it.
  if (ProfilePicker::IsOpen()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTaskAndReplyWithResult(
        FROM_HERE, base::BindOnce(&AuthenticateOverPicker, message),
        std::move(done));
    return;
  }

  if (GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser()) {
    // Why a zero validity period: every first window of a locked profile
    // asks; an earlier password-manager re-auth must not unlock it.
    std::unique_ptr<device_reauth::DeviceAuthenticator> auth =
        ChromeDeviceAuthenticatorFactory::GetForProfile(
            profile, device_reauth::DeviceAuthParams(
                         base::TimeDelta(),
                         device_reauth::DeviceAuthSource::kDeviceLockPage));
    device_reauth::DeviceAuthenticator* const raw = auth.get();
    raw->AuthenticateWithMessage(
        message,
        base::BindOnce(&OnHelloAnswered, std::move(auth), std::move(done)));
    return;
  }

  // No window can own the prompt (the profile was opened from outside, with
  // nothing on screen): show the picker, where picking the profile asks.
  LOG(WARNING) << "EG profile lock: no window to own the unlock prompt";
  ProfilePicker::Show(ProfilePicker::Params::FromEntryPoint(
      ProfilePicker::EntryPoint::kProfileLocked));
  std::move(done).Run(false);
}

}  // namespace

void InstallUnlockPrompt() {
  SetUnlockPrompt(base::BindRepeating(&ShowWindowsPrompt));
}

bool CanLock() {
  PrefService* const local_state =
      g_browser_process ? g_browser_process->local_state() : nullptr;
  return local_state &&
         password_manager_util_win::CanAuthenticateWithScreenLock(local_state);
}

}  // namespace eg::profile_lock
