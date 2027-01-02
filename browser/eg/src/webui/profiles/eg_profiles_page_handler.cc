// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/webui/profiles/eg_profiles_page_handler.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/json/values_util.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/device_reauth/chrome_device_authenticator_factory.h"
#include "chrome/browser/eg/google_account/eg_google_account_avatar.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/links/eg_link_profile.h"
#include "chrome/browser/eg/links/eg_link_rules.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profile_lock/eg_profile_lock.h"
#include "chrome/browser/eg/profile_lock/eg_profile_unlock.h"
#include "chrome/browser/eg/profiles/eg_profile_color.h"
#include "chrome/browser/eg/startup/eg_startup_profiles.h"
#include "chrome/browser/eg/temp_profile/eg_temp_profile.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "components/device_reauth/device_authenticator.h"
#include "components/device_reauth/device_reauth_metrics_util.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace eg::webui {

namespace {

// EgProfileMeta keys (docs/architecture.md section 4.1) not yet named by
// another EG file. "color" and "open_at_startup" match eg_profile_color.cc
// and eg_startup_profiles.h.
constexpr char kColorKey[] = "color";
constexpr char kGroupKey[] = "group";
constexpr char kIconKey[] = "icon";
constexpr char kLockWithHelloKey[] = "lock_with_hello";
constexpr char kDefaultSearchKey[] = "default_search";

// Avatar size sent to the page (build-6 plan: 64 px PNG data URL).
constexpr int kAvatarSizePx = 64;
// Why 500 ms: a window close and the memory check that follows it arrive
// close together; one push covers both, well inside the 2 s rule.
constexpr base::TimeDelta kNotifyDelay = base::Milliseconds(500);
constexpr uint64_t kBytesPerMb = 1024 * 1024;

uint32_t ToMb(uint64_t bytes) {
  const uint64_t mb = bytes / kBytesPerMb;
  return mb > std::numeric_limits<uint32_t>::max()
             ? std::numeric_limits<uint32_t>::max()
             : static_cast<uint32_t>(mb);
}

// True while `profile` has at least one browser window.
bool HasWindow(Profile* profile) {
  if (!profile) {
    return false;
  }
  ProfileBrowserCollection* const windows =
      ProfileBrowserCollection::GetForProfile(profile);
  return windows && !windows->IsEmpty();
}

bool IsValidUuid(const std::string& id) {
  return base::Uuid::ParseLowercase(id).is_valid();
}

// Why both checks: the colour must be "#RRGGBB" (the page draws it) and
// parse the same way the frame tint does.
bool IsValidColor(const std::string& color) {
  return color.size() == 7 && color[0] == '#' &&
         eg::ParseProfileColor(color).has_value();
}

std::vector<eg::mojom::LinkRulePtr> ReadLinkRules(const base::ListValue& list) {
  std::vector<eg::mojom::LinkRulePtr> rules;
  for (const base::Value& value : list) {
    if (rules.size() >= eg::links::kMaxLinkRules) {
      break;
    }
    const base::DictValue* dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString(eg::links::kRuleIdKey);
    const std::string* pattern = dict->FindString(eg::links::kRulePatternKey);
    const std::string* profile_id =
        dict->FindString(eg::links::kRuleProfileIdKey);
    // Why skip and not fail: a hand-edited Local State must not blank the
    // page; the editor saves only valid rules back.
    if (!id || !pattern || !profile_id) {
      continue;
    }
    auto rule = eg::mojom::LinkRule::New();
    rule->id = *id;
    rule->pattern = *pattern;
    rule->eg_profile_id = *profile_id;
    rule->enabled =
        dict->FindBool(eg::links::kRuleEnabledKey).value_or(true);
    rule->created_at =
        base::ValueToTime(dict->Find(eg::links::kRuleCreatedAtKey))
            .value_or(base::Time());
    rules.push_back(std::move(rule));
  }
  return rules;
}

}  // namespace

// Pushes the page after every memory check (about every 30 s). The policy
// belongs to the Performance Manager graph and may go away first, so it is
// only touched while it is still the live one (same rule as the memory
// page's DefaultMemorySource).
class EgProfilesPageHandler::MemoryWatcher
    : public eg::memory::EgMemoryPolicy::Observer {
 public:
  explicit MemoryWatcher(base::RepeatingClosure on_changed)
      : on_changed_(std::move(on_changed)) {
    Attach();
  }
  MemoryWatcher(const MemoryWatcher&) = delete;
  MemoryWatcher& operator=(const MemoryWatcher&) = delete;
  ~MemoryWatcher() override {
    if (observed_ && eg::memory::EgMemoryPolicy::Get() == observed_) {
      observed_->RemoveObserver(this);
    }
  }

  // Observes the live policy. Why again later: the page may open before the
  // policy exists (a restored tab at startup), or the graph may replace it;
  // a stale policy is never touched (it may be freed).
  void Attach() {
    eg::memory::EgMemoryPolicy* policy = eg::memory::EgMemoryPolicy::Get();
    if (policy == observed_) {
      return;
    }
    observed_ = policy;
    if (policy) {
      policy->AddObserver(this);
    }
  }

  // eg::memory::EgMemoryPolicy::Observer:
  void OnMemorySnapshotUpdated(
      const eg::memory::EgMemorySnapshot& snapshot) override {
    on_changed_.Run();
  }

 private:
  base::RepeatingClosure on_changed_;
  raw_ptr<eg::memory::EgMemoryPolicy, DisableDanglingPtrDetection> observed_ =
      nullptr;
};

EgProfilesPageHandler::EgProfilesPageHandler(
    ProfileManager* profile_manager,
    PrefService* local_state,
    const base::FilePath& current_profile_path,
    mojo::PendingRemote<eg::mojom::ProfilesPage> page,
    mojo::PendingReceiver<eg::mojom::ProfilesPageHandler> receiver)
    : profile_manager_(profile_manager),
      storage_(&profile_manager->GetProfileAttributesStorage()),
      local_state_(local_state),
      current_profile_path_(current_profile_path),
      can_lock_(eg::profile_lock::CanLock()),
      page_(std::move(page)),
      receiver_(this, std::move(receiver)) {
  storage_observation_.Observe(storage_.get());
  // Why Local State: EgProfileMeta and link rules are browser-wide, so a
  // change made in another profile's window shows here at once.
  pref_registrar_.Init(local_state_);
  pref_registrar_.Add(eg::pref_names::kProfiles,
                      base::BindRepeating(&EgProfilesPageHandler::NotifyPage,
                                          base::Unretained(this)));
  pref_registrar_.Add(eg::pref_names::kLinkRules,
                      base::BindRepeating(&EgProfilesPageHandler::NotifyPage,
                                          base::Unretained(this)));
  if (GlobalBrowserCollection* windows =
          GlobalBrowserCollection::GetInstance()) {
    browser_observation_.Observe(windows);
  }
  // Why Unretained: the watcher is a member, destroyed before this handler.
  memory_watcher_ = std::make_unique<MemoryWatcher>(base::BindRepeating(
      &EgProfilesPageHandler::ScheduleNotify, base::Unretained(this)));
}

EgProfilesPageHandler::~EgProfilesPageHandler() = default;

eg::mojom::ProfilesPageDataPtr EgProfilesPageHandler::BuildPageData() const {
  auto data = eg::mojom::ProfilesPageData::New();
  const base::DictValue& all_meta =
      local_state_->GetDict(eg::pref_names::kProfiles);
  // Memory per profile path from the last check; empty without the policy
  // (early startup, tests), and then every profile shows 0.
  std::map<base::FilePath, uint64_t> bytes_by_path;
  if (eg::memory::EgMemoryPolicy* policy = eg::memory::EgMemoryPolicy::Get()) {
    for (const eg::memory::EgProfileMemory& p :
         policy->GetSnapshot().profiles) {
      bytes_by_path[p.profile_path] += p.bytes;
    }
  }
  for (ProfileAttributesEntry* entry : storage_->GetAllProfilesAttributes()) {
    // Why: omitted entries are half-created or being deleted; Chromium's
    // own profile picker hides them too.
    if (entry->IsOmitted()) {
      continue;
    }
    auto info = eg::mojom::ProfileInfo::New();
    info->eg_profile_id = entry->GetEgProfileId();
    info->name = base::UTF16ToUTF8(entry->GetName());
    info->is_current = entry->GetPath() == current_profile_path_;
    // Why both: IsTemporary() needs the loaded profile; a temporary profile
    // is loaded while it is open, and the entry flag covers the rest.
    Profile* loaded = profile_manager_->GetProfileByPath(entry->GetPath());
    info->is_temporary = loaded ? eg::temp_profile::IsTemporary(loaded)
                                : entry->IsEphemeral();
    info->is_open = HasWindow(loaded);
    if (info->is_open) {
      auto it = bytes_by_path.find(entry->GetPath());
      info->memory_mb = it == bytes_by_path.end() ? 0 : ToMb(it->second);
    }
    // Why the Chromium user name as a fallback: a profile signed in to
    // Chrome (or imported from Chrome) has its email there before the
    // Google account service has read it.
    info->email =
        eg::google_account::ReadGoogleAccountMeta(*local_state_,
                                                  info->eg_profile_id)
            .email;
    if (info->email.empty()) {
      info->email = base::UTF16ToUTF8(entry->GetUserName());
    }
    info->avatar_data_url = AvatarDataUrl(entry->GetPath());
    // Why FindDict and not a dotted path: the keys are uuids, kept whole.
    if (const base::DictValue* meta = all_meta.FindDict(info->eg_profile_id)) {
      if (const std::string* color = meta->FindString(kColorKey)) {
        info->color = *color;
      }
      if (const std::string* group = meta->FindString(kGroupKey)) {
        info->group = *group;
      }
      int icon = meta->FindInt(kIconKey).value_or(0);
      info->icon = static_cast<uint8_t>(
          icon >= 0 && icon < kProfileIconCount ? icon : 0);
      info->lock_with_hello = meta->FindBool(kLockWithHelloKey).value_or(false);
      info->open_at_startup =
          meta->FindBool(eg::startup::kOpenAtStartupKey).value_or(false);
      if (const std::string* search = meta->FindString(kDefaultSearchKey)) {
        info->default_search = *search;
      }
    }
    data->profiles.push_back(std::move(info));
  }
  // Why sort here: every open page shows the same order, by name.
  std::ranges::sort(data->profiles, [](const eg::mojom::ProfileInfoPtr& a,
                                       const eg::mojom::ProfileInfoPtr& b) {
    return a->name < b->name;
  });
  data->can_lock = can_lock_;
  data->link_rules =
      ReadLinkRules(local_state_->GetList(eg::pref_names::kLinkRules));
  return data;
}

ProfileAttributesEntry* EgProfilesPageHandler::FindEntry(
    const std::string& eg_profile_id) const {
  if (eg_profile_id.empty()) {
    return nullptr;
  }
  for (ProfileAttributesEntry* entry : storage_->GetAllProfilesAttributes()) {
    if (!entry->IsOmitted() && entry->GetEgProfileId() == eg_profile_id) {
      return entry;
    }
  }
  return nullptr;
}

void EgProfilesPageHandler::NotifyPage() {
  notify_timer_.Stop();
  page_->OnPageDataChanged(BuildPageData());
}

void EgProfilesPageHandler::ScheduleNotify() {
  memory_watcher_->Attach();
  if (!notify_timer_.IsRunning()) {
    notify_timer_.Start(FROM_HERE, kNotifyDelay, this,
                        &EgProfilesPageHandler::NotifyPage);
  }
}

const std::string& EgProfilesPageHandler::AvatarDataUrl(
    const base::FilePath& path) const {
  auto it = avatar_cache_.find(path);
  if (it == avatar_cache_.end()) {
    it = avatar_cache_
             .emplace(path, eg::google_account::GetAvatarDataUrl(
                                path, kAvatarSizePx))
             .first;
  }
  return it->second;
}

void EgProfilesPageHandler::GetPageData(GetPageDataCallback callback) {
  memory_watcher_->Attach();
  std::move(callback).Run(BuildPageData());
}

void EgProfilesPageHandler::OpenProfile(const std::string& eg_profile_id) {
  // Why the link-rule lookup: it already skips locked, hidden and deleted
  // profiles, which must not open from here either.
  base::FilePath path = eg::links::GetOpenableProfilePath(eg_profile_id);
  if (path.empty()) {
    LOG(WARNING) << "eg-profiles: no openable profile for id "
                 << eg_profile_id;
    return;
  }
  // Why always_create false: focus the profile's window if one is open.
  ::profiles::SwitchToProfile(path, /*always_create=*/false);
}

void EgProfilesPageHandler::OpenProfilePicker() {
  // Same entry point as the profile menu's "Manage profiles": the picker
  // with every profile and its "Add" card.
  ProfilePicker::Show(ProfilePicker::Params::FromEntryPoint(
      ProfilePicker::EntryPoint::kProfileMenuManageProfiles));
}

void EgProfilesPageHandler::CloseProfile(const std::string& eg_profile_id) {
  ProfileAttributesEntry* entry = FindEntry(eg_profile_id);
  Profile* loaded =
      entry ? profile_manager_->GetProfileByPath(entry->GetPath()) : nullptr;
  if (!HasWindow(loaded)) {
    return;
  }
  // Why CloseProfileWindows: it closes every window of the profile and
  // still runs the pages' beforeunload prompts, so no typed text is lost
  // without asking. It deletes nothing (a temporary profile deletes its own
  // data when its last window closes; the page warns first).
  ::profiles::CloseProfileWindows(loaded);
}

void EgProfilesPageHandler::UpdateProfile(eg::mojom::ProfileInfoPtr info,
                                          UpdateProfileCallback callback) {
  if (info) {
    info->group =
        std::string(base::TrimWhitespaceASCII(info->group, base::TRIM_ALL));
  }
  // Why code points: the page counts [...group].length, so both sides agree
  // on emoji and other characters outside the BMP.
  std::optional<size_t> group_chars =
      info ? base::CountUnicodeCharacters(info->group, kMaxGroupChars + 1)
           : std::nullopt;
  if (!info || !HasProfile(info->eg_profile_id) ||
      (!info->color.empty() && !IsValidColor(info->color)) ||
      !group_chars || *group_chars > kMaxGroupChars ||
      info->icon >= kProfileIconCount ||
      info->default_search.size() > kMaxSearchIdChars) {
    std::move(callback).Run(false);
    return;
  }
  {
    ScopedDictPrefUpdate update(local_state_, eg::pref_names::kProfiles);
    base::DictValue* meta = update->EnsureDict(info->eg_profile_id);
    if (info->color.empty()) {
      meta->Remove(kColorKey);
    } else {
      meta->Set(kColorKey, info->color);
    }
    meta->Set(kGroupKey, info->group);
    meta->Set(kIconKey, static_cast<int>(info->icon));
    meta->Set(eg::startup::kOpenAtStartupKey, info->open_at_startup);
    meta->Set(kDefaultSearchKey, info->default_search);
  }
  std::move(callback).Run(true);
}

void EgProfilesPageHandler::SetLinkRules(
    std::vector<eg::mojom::LinkRulePtr> rules,
    SetLinkRulesCallback callback) {
  if (rules.size() > eg::links::kMaxLinkRules) {
    std::move(callback).Run(false);
    return;
  }
  base::ListValue list;
  std::set<std::string> ids;
  for (const eg::mojom::LinkRulePtr& rule : rules) {
    std::string pattern =
        rule ? eg::links::NormalizePattern(rule->pattern) : std::string();
    // Why all or nothing: a half-saved rule list would send links to the
    // wrong profile without the user seeing why.
    if (!rule || !IsValidUuid(rule->id) || !ids.insert(rule->id).second ||
        pattern.empty() || !HasProfile(rule->eg_profile_id)) {
      std::move(callback).Run(false);
      return;
    }
    base::DictValue dict;
    dict.Set(eg::links::kRuleIdKey, rule->id);
    dict.Set(eg::links::kRulePatternKey, pattern);
    dict.Set(eg::links::kRuleProfileIdKey, rule->eg_profile_id);
    dict.Set(eg::links::kRuleEnabledKey, rule->enabled);
    dict.Set(eg::links::kRuleCreatedAtKey,
             base::TimeToValue(rule->created_at.is_null() ? base::Time::Now()
                                                          : rule->created_at));
    list.Append(std::move(dict));
  }
  local_state_->SetList(eg::pref_names::kLinkRules, std::move(list));
  std::move(callback).Run(true);
}

void EgProfilesPageHandler::CreateTemporaryProfile(
    CreateTemporaryProfileCallback callback) {
  // Why a weak pointer: the page may close before the profile is created;
  // the callback must then not touch this handler. Mojo drops the reply
  // when the pipe is gone.
  eg::temp_profile::CreateAndOpen(base::BindOnce(
      [](base::WeakPtr<EgProfilesPageHandler> handler,
         CreateTemporaryProfileCallback callback, Profile* profile) {
        if (!handler) {
          return;
        }
        std::move(callback).Run(profile != nullptr);
      },
      weak_factory_.GetWeakPtr(), std::move(callback)));
}

void EgProfilesPageHandler::SetLockWithHello(
    const std::string& eg_profile_id,
    bool locked,
    SetLockWithHelloCallback callback) {
  ProfileAttributesEntry* entry = FindEntry(eg_profile_id);
  // Why only the own profile may be unlocked: turning the lock off for
  // another profile from here would skip its Windows Hello prompt.
  // Why no lock without Hello or a password: the lock would be a prompt
  // nobody can pass.
  if (!entry || (!locked && entry->GetPath() != current_profile_path_) ||
      (locked && !can_lock_) || unlock_authenticator_) {
    std::move(callback).Run(false);
    return;
  }
  if (!locked) {
    // Why ask again to turn it off: whoever sits at an unlocked window must
    // not remove the lock without the Windows Hello or password check.
    Profile* current = profile_manager_->GetProfileByPath(current_profile_path_);
    if (!current) {
      std::move(callback).Run(false);
      return;
    }
    // Why a zero validity period and the password manager's authenticator:
    // an earlier password re-auth must not count (same as the unlock prompt).
    unlock_authenticator_ = ChromeDeviceAuthenticatorFactory::GetForProfile(
        current, device_reauth::DeviceAuthParams(
                     base::TimeDelta(),
                     device_reauth::DeviceAuthSource::kDeviceLockPage));
    unlock_authenticator_->AuthenticateWithMessage(
        u"Turn off the lock of this profile",
        base::BindOnce(&EgProfilesPageHandler::OnUnlockAuthenticated,
                       weak_factory_.GetWeakPtr(), eg_profile_id,
                       std::move(callback)));
    return;
  }
  std::move(callback).Run(WriteLock(eg_profile_id, entry->GetPath(), true));
}

void EgProfilesPageHandler::OnUnlockAuthenticated(
    const std::string& eg_profile_id,
    SetLockWithHelloCallback callback,
    bool success) {
  // Why post the reset: the authenticator may answer from inside its own
  // call, and must not be deleted there.
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
      FROM_HERE, std::move(unlock_authenticator_));
  ProfileAttributesEntry* entry = FindEntry(eg_profile_id);
  if (!success || !entry) {
    std::move(callback).Run(false);
    return;
  }
  std::move(callback).Run(WriteLock(eg_profile_id, entry->GetPath(), false));
}

bool EgProfilesPageHandler::WriteLock(const std::string& eg_profile_id,
                                      const base::FilePath& path,
                                      bool locked) {
  // Why the loaded profile when there is one: SetLockedWithHello() also
  // refuses guest and other non-regular profiles.
  if (Profile* loaded = profile_manager_->GetProfileByPath(path)) {
    return eg::profile_lock::SetLockedWithHello(loaded, locked);
  }
  // A profile that is not loaded: write the same EgProfileMeta key.
  ScopedDictPrefUpdate update(local_state_, eg::pref_names::kProfiles);
  update->EnsureDict(eg_profile_id)->Set(kLockWithHelloKey, locked);
  return true;
}

void EgProfilesPageHandler::OnProfileAdded(const base::FilePath& profile_path) {
  NotifyPage();
}

void EgProfilesPageHandler::OnProfileWasRemoved(
    const base::FilePath& profile_path,
    const std::u16string& profile_name) {
  avatar_cache_.erase(profile_path);
  NotifyPage();
}

void EgProfilesPageHandler::OnProfileNameChanged(
    const base::FilePath& profile_path,
    const std::u16string& old_profile_name) {
  NotifyPage();
}

void EgProfilesPageHandler::OnProfileAvatarChanged(
    const base::FilePath& profile_path) {
  avatar_cache_.erase(profile_path);
  NotifyPage();
}

void EgProfilesPageHandler::OnProfileHighResAvatarLoaded(
    const base::FilePath& profile_path) {
  avatar_cache_.erase(profile_path);
  ScheduleNotify();
}

void EgProfilesPageHandler::OnBrowserCreated(BrowserWindowInterface* browser) {
  ScheduleNotify();
}

void EgProfilesPageHandler::OnBrowserClosed(BrowserWindowInterface* browser) {
  // Why later: the closing window may still count in its profile's
  // collection while observers run.
  ScheduleNotify();
}

}  // namespace eg::webui
