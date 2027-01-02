// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-newtab handler. See eg_newtab_page_handler.h.

#include "chrome/browser/eg/webui/newtab/eg_newtab_page_handler.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/stringprintf.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/eg/google_account/eg_google_account_avatar.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/google_account/eg_google_account_service.h"
#include "chrome/browser/eg/links/eg_link_profile.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profiles/eg_profile_color.h"
#include "chrome/browser/eg/search/eg_search_default.h"
#include "chrome/browser/eg/shields/net/eg_shields_blocked_counter.h"
#include "chrome/browser/eg/webui/newtab/eg_ntp_shortcuts.h"
#include "chrome/browser/history/top_sites_factory.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/omnibox/omnibox_view.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "chrome/browser/ui/search/omnibox_utils.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

namespace eg::webui {

namespace {

namespace pn = eg::pref_names;

// Why 2 s: the page redraws its cards on every push; more often only costs
// renderer time and the owner cannot read it anyway (build-6.md W2 rule).
constexpr base::TimeDelta kPushInterval = base::Seconds(2);
// Why 10 s: the memory card is a glance-level number (as eg-memory).
constexpr base::TimeDelta kMemoryPushInterval = base::Seconds(10);
// Why 2 s: discarded tabs give their memory back over a second or so.
constexpr base::TimeDelta kAfterFreeDelay = base::Seconds(2);
constexpr base::TimeDelta kFreeMinInterval = base::Seconds(2);

constexpr size_t kMaxMostVisited = 8;
constexpr int kAvatarSizePx = 64;
// Why a cap: a paste is a search or a URL; a whole document in the omnibox
// only slows the suggestion providers down.
constexpr size_t kMaxPasteChars = 2048;

// Prepopulated engine ids of Chromium's prepopulated_engines.json (Helium's
// restore-google.patch keeps Google at id 1 as "break_stuff_google").
constexpr int kGooglePrepopulateId = 1;
constexpr int kBingPrepopulateId = 3;
constexpr char kGoogleEngineId[] = "google";
constexpr char kBingEngineId[] = "bing";

// Why 1 s: TopSites answers at once when loaded; a broken history
// database must not leave the new tab page blank.
constexpr base::TimeDelta kMostVisitedWait = base::Seconds(1);

uint32_t BytesToMb(uint64_t bytes) {
  return static_cast<uint32_t>((bytes + 512 * 1024) / (1024 * 1024));
}

// "google", "bing", or the engine's keyword.
std::string EngineIdOf(const TemplateURL& turl) {
  // Why the keyword too: a profile may hold a user-added copy of the engine
  // with no prepopulate id.
  if (turl.prepopulate_id() == kGooglePrepopulateId ||
      turl.keyword() == u"google.com") {
    return kGoogleEngineId;
  }
  if (turl.prepopulate_id() == kBingPrepopulateId ||
      turl.keyword() == u"bing.com") {
    return kBingEngineId;
  }
  return base::UTF16ToUTF8(turl.keyword());
}

eg::mojom::NtpEnginePtr MakeEngine(const TemplateURL& turl) {
  auto engine = eg::mojom::NtpEngine::New();
  engine->id = EngineIdOf(turl);
  engine->name = base::UTF16ToUTF8(turl.short_name());
  return engine;
}

// The first word of a full name ("Ada Lovelace" gives "Ada").
std::string FirstWord(std::string_view name) {
  std::string_view trimmed = base::TrimWhitespaceASCII(name, base::TRIM_ALL);
  return std::string(trimmed.substr(0, trimmed.find_first_of(" \t")));
}

// Leading "javascript:" schemes removed, as Chromium's own omnibox paste
// does, so a pasted script never runs from the address bar.
std::u16string StripJavascriptSchemes(std::u16string text) {
  static constexpr std::u16string_view kJavascript = u"javascript:";
  for (;;) {
    text = std::u16string(base::TrimWhitespace(text, base::TRIM_LEADING));
    if (!base::StartsWith(text, kJavascript,
                          base::CompareCase::INSENSITIVE_ASCII)) {
      return text;
    }
    text.erase(0, kJavascript.size());
  }
}

bool IsLeadSurrogate(char16_t c) {
  return (c & 0xFC00) == 0xD800;
}

bool IsRegularProfile(const Profile* profile) {
  return profile && !profile->IsOffTheRecord() && !profile->IsGuestSession() &&
         !profile->IsSystemProfile();
}

bool HasBrowserWindow(Profile* profile) {
  ProfileBrowserCollection* const collection =
      ProfileBrowserCollection::GetForProfile(profile);
  return collection && !collection->IsEmpty();
}

}  // namespace

EgNewTabPageHandler::EgNewTabPageHandler(
    Profile* profile,
    ProfileManager* profile_manager,
    PrefService* local_state,
    content::WebContents* web_contents,
    mojo::PendingRemote<eg::mojom::NewTabPage> page,
    mojo::PendingReceiver<eg::mojom::NewTabPageHandler> receiver)
    : content::WebContentsObserver(web_contents),
      profile_(profile),
      profile_manager_(profile_manager),
      local_state_(local_state),
      page_(std::move(page)),
      receiver_(this, std::move(receiver)) {
  visible_ = !web_contents ||
             web_contents->GetVisibility() == content::Visibility::VISIBLE;

  // Why base::Unretained in every callback below: the registrars, the
  // observations and the timers are members, so they stop calling back
  // before this object is gone.
  PrefService* prefs = profile_->GetPrefs();
  profile_pref_registrar_.Init(prefs);
  if (HasShortcutsPref()) {
    profile_pref_registrar_.Add(
        pn::kNtpShortcuts,
        base::BindRepeating(&EgNewTabPageHandler::RequestPush,
                            base::Unretained(this)));
  }
  if (local_state_) {
    // Why Local State: the profile colour and the Google email and name
    // (EgProfileMeta) live there, written by other profiles' code too.
    local_state_registrar_.Init(local_state_);
    if (local_state_->FindPreference(pn::kProfiles)) {
      local_state_registrar_.Add(
          pn::kProfiles,
          base::BindRepeating(&EgNewTabPageHandler::RequestPush,
                              base::Unretained(this)));
    }
  }
  if (profile_manager_) {
    storage_observation_.Observe(
        &profile_manager_->GetProfileAttributesStorage());
  }
  if (TemplateURLService* service =
          TemplateURLServiceFactory::GetForProfile(profile_)) {
    template_url_observation_.Observe(service);
    // Why: the engine switch needs the engine list; Load() does nothing
    // when the service is already loaded.
    service->Load();
  }
  if (GlobalBrowserCollection* collection =
          GlobalBrowserCollection::GetInstance()) {
    browser_observation_.Observe(collection);
    // Why: the browser collection goes away during shutdown, possibly
    // before this page; stop observing it first (as profile_lock does).
    terminating_subscription_ = browser_shutdown::AddAppTerminatingCallback(
        base::BindOnce(&EgNewTabPageHandler::OnAppTerminating,
                       base::Unretained(this)));
  }
  ObserveMemoryPolicy();

  top_sites_ = TopSitesFactory::GetForProfile(profile_);
  if (top_sites_) {
    top_sites_observation_.Observe(top_sites_.get());
    // Why: Chromium's NTP asks TopSites to catch up with history when it
    // opens (InstantService::OnNewTabPageOpened); ours does the same.
    top_sites_->SyncWithHistory();
    FetchMostVisited();
    if (!most_visited_ready_) {
      most_visited_timer_.Start(
          FROM_HERE, kMostVisitedWait,
          base::BindOnce(&EgNewTabPageHandler::AnswerPendingPageData,
                         base::Unretained(this)));
    }
  } else {
    most_visited_ready_ = true;
  }
}

EgNewTabPageHandler::~EgNewTabPageHandler() {
  if (observed_policy_ &&
      eg::memory::EgMemoryPolicy::Get() == observed_policy_) {
    observed_policy_->RemoveObserver(this);
  }
}

// ---- NewTabPageHandler ----

void EgNewTabPageHandler::GetPageData(GetPageDataCallback callback) {
  if (!most_visited_ready_) {
    // Why wait: TopSites answers at once when loaded, and otherwise as soon
    // as it loads; a first paint without the most visited row would jump.
    pending_page_data_.push_back(std::move(callback));
    return;
  }
  std::move(callback).Run(BuildPageData());
}

void EgNewTabPageHandler::AddShortcut(const std::string& title,
                                      const std::string& url,
                                      AddShortcutCallback callback) {
  base::ListValue list = ReadShortcutsPref();
  const bool ok =
      HasShortcutsPref() && eg::webui::AddShortcut(list, title, url);
  if (ok) {
    WriteShortcuts(std::move(list));
  }
  std::move(callback).Run(ok);
}

void EgNewTabPageHandler::UpdateShortcut(const std::string& old_url,
                                         const std::string& title,
                                         const std::string& url,
                                         UpdateShortcutCallback callback) {
  base::ListValue list = ReadShortcutsPref();
  const bool ok = HasShortcutsPref() &&
                  eg::webui::UpdateShortcut(list, old_url, title, url);
  if (ok) {
    WriteShortcuts(std::move(list));
  }
  std::move(callback).Run(ok);
}

void EgNewTabPageHandler::RemoveShortcut(const std::string& url,
                                         RemoveShortcutCallback callback) {
  base::ListValue list = ReadShortcutsPref();
  const bool ok = HasShortcutsPref() && eg::webui::RemoveShortcut(list, url);
  if (ok) {
    WriteShortcuts(std::move(list));
  }
  std::move(callback).Run(ok);
}

void EgNewTabPageHandler::MoveShortcut(const std::string& url,
                                       uint32_t new_index,
                                       MoveShortcutCallback callback) {
  base::ListValue list = ReadShortcutsPref();
  const bool ok =
      HasShortcutsPref() && eg::webui::MoveShortcut(list, url, new_index);
  if (ok) {
    WriteShortcuts(std::move(list));
  }
  std::move(callback).Run(ok);
}

void EgNewTabPageHandler::RemoveMostVisited(const std::string& url) {
  const GURL gurl(url);
  if (!top_sites_ || !gurl.is_valid() || !gurl.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  // TopSitesChanged(BLOCKED_URLS) follows and refreshes the row.
  top_sites_->AddBlockedUrl(gurl);
}

void EgNewTabPageHandler::UndoRemoveMostVisited(const std::string& url) {
  const GURL gurl(url);
  if (!top_sites_ || !gurl.is_valid() || !gurl.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  top_sites_->RemoveBlockedUrl(gurl);
}

void EgNewTabPageHandler::SetSearchEngine(const std::string& engine_id,
                                          SetSearchEngineCallback callback) {
  // Why only these two: the switch next to the box offers Google and Bing
  // (B6-D8); other engines are chosen in chrome://settings/search. Any
  // other id (a keyword) returns false.
  if (engine_id != kGoogleEngineId && engine_id != kBingEngineId) {
    std::move(callback).Run(false);
    return;
  }
  // Why the shared helper: the palette and Settings -> Xenon switch the
  // engine the same way (A5/A6); this page never writes the service itself.
  eg::search::SetDefaultEngine(profile_, engine_id);
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  const TemplateURL* current =
      service ? service->GetDefaultSearchProvider() : nullptr;
  std::move(callback).Run(current && EngineIdOf(*current) == engine_id);
}

void EgNewTabPageHandler::FocusOmnibox(const std::string& text) {
  content::WebContents* contents = web_contents();
  const tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  // Why the active tab only: the omnibox belongs to the window; a page in a
  // background tab must never steal it.
  if (!tab || !tab->IsActivated()) {
    return;
  }
  std::u16string paste = StripJavascriptSchemes(
      base::CollapseWhitespace(base::UTF8ToUTF16(text), true));
  if (paste.empty()) {
    // Chromium's fakebox path (SearchTabHelper::FocusOmnibox): invisible
    // focus, caret hidden, existing text selected, so the next key the user
    // types goes straight into the omnibox, which then shows its popup.
    search::FocusOmnibox(/*focus=*/true, contents);
    return;
  }
  LocationBar* location_bar = GetLocationBar();
  if (!location_bar) {
    return;
  }
  if (paste.size() > kMaxPasteChars) {
    paste.resize(kMaxPasteChars);
    if (IsLeadSurrogate(paste.back())) {
      paste.pop_back();
    }
  }
  // A paste: visible focus and the text as if the user had typed it, with
  // the suggestion popup open (B6-D8, C6).
  location_bar->FocusLocation(/*is_user_initiated=*/true,
                              /*clear_focus_if_failed=*/false);
  if (OmniboxView* view = location_bar->GetOmniboxView()) {
    view->SetUserText(paste, /*update_popup=*/true);
  }
}

void EgNewTabPageHandler::FreeMemoryNow(FreeMemoryNowCallback callback) {
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_free_.is_null() && now - last_free_ < kFreeMinInterval) {
    std::move(callback).Run(0);
    return;
  }
  last_free_ = now;
  eg::memory::EgMemoryPolicy* policy = eg::memory::EgMemoryPolicy::Get();
  const int slept = policy ? policy->FreeMemoryNow() : 0;
  std::move(callback).Run(static_cast<uint32_t>(std::max(0, slept)));
  after_free_timer_.Start(FROM_HERE, kAfterFreeDelay,
                          base::BindOnce(&EgNewTabPageHandler::RequestPush,
                                         base::Unretained(this)));
}

void EgNewTabPageHandler::OpenProfilePicker() {
  ProfilePicker::Show(ProfilePicker::Params::FromEntryPoint(
      ProfilePicker::EntryPoint::kProfileMenuManageProfiles));
}

void EgNewTabPageHandler::OpenProfile(const std::string& eg_profile_id) {
  // Why the link-rule lookup (as eg-profiles): it already skips locked,
  // hidden and deleted profiles, which must not open from here either.
  base::FilePath path = eg::links::GetOpenableProfilePath(eg_profile_id);
  if (path.empty()) {
    LOG(WARNING) << "eg-newtab: no openable profile for id " << eg_profile_id;
    return;
  }
  // Why always_create false: focus the profile's window if one is open.
  profiles::SwitchToProfile(path, /*always_create=*/false);
}

// ---- Observers ----

void EgNewTabPageHandler::OnVisibilityChanged(content::Visibility visibility) {
  const bool visible = visibility == content::Visibility::VISIBLE;
  if (visible == visible_) {
    return;
  }
  visible_ = visible;
  if (visible_) {
    ObserveMemoryPolicy();
    // Why always: the memory and shields numbers shown before the tab was
    // hidden are stale even if nothing else changed.
    RequestPush();
  }
}

void EgNewTabPageHandler::TopSitesLoaded(history::TopSites* top_sites) {
  FetchMostVisited();
}

void EgNewTabPageHandler::TopSitesChanged(history::TopSites* top_sites,
                                          ChangeReason change_reason) {
  FetchMostVisited();
}

void EgNewTabPageHandler::OnProfileAdded(const base::FilePath& profile_path) {
  RequestPush();
}

void EgNewTabPageHandler::OnProfileWasRemoved(
    const base::FilePath& profile_path,
    const std::u16string& profile_name) {
  avatar_cache_.erase(profile_path);
  RequestPush();
}

void EgNewTabPageHandler::OnProfileNameChanged(
    const base::FilePath& profile_path,
    const std::u16string& old_profile_name) {
  RequestPush();
}

void EgNewTabPageHandler::OnProfileAvatarChanged(
    const base::FilePath& profile_path) {
  avatar_cache_.erase(profile_path);
  RequestPush();
}

void EgNewTabPageHandler::OnProfileHighResAvatarLoaded(
    const base::FilePath& profile_path) {
  avatar_cache_.erase(profile_path);
  RequestPush();
}

void EgNewTabPageHandler::OnTemplateURLServiceChanged() {
  RequestPush();
}

void EgNewTabPageHandler::OnTemplateURLServiceShuttingDown() {
  template_url_observation_.Reset();
}

void EgNewTabPageHandler::OnBrowserCreated(BrowserWindowInterface* browser) {
  RequestPush();
}

void EgNewTabPageHandler::OnBrowserClosed(BrowserWindowInterface* browser) {
  RequestPush();
}

void EgNewTabPageHandler::OnMemorySnapshotUpdated(
    const eg::memory::EgMemorySnapshot& snapshot) {
  if (!visible_) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (!last_memory_push_.is_null() &&
      now - last_memory_push_ < kMemoryPushInterval) {
    return;
  }
  last_memory_push_ = now;
  RequestPush();
}

// ---- Page data ----

eg::mojom::NewTabPageDataPtr EgNewTabPageHandler::BuildPageData() {
  ObserveMemoryPolicy();
  auto data = eg::mojom::NewTabPageData::New();

  data->me = BuildProfile(profile_);
  data->me->is_open = true;
  if (profile_manager_) {
    for (Profile* loaded : profile_manager_->GetLoadedProfiles()) {
      if (IsRegularProfile(loaded) && HasBrowserWindow(loaded)) {
        data->open_profiles.push_back(BuildProfile(loaded));
      }
    }
    std::ranges::sort(data->open_profiles,
                      [](const eg::mojom::NtpProfilePtr& a,
                         const eg::mojom::NtpProfilePtr& b) {
                        return a->name < b->name;
                      });
    uint32_t count = 0;
    for (ProfileAttributesEntry* entry : profile_manager_
                                             ->GetProfileAttributesStorage()
                                             .GetAllProfilesAttributes()) {
      // Why: omitted entries are half-created or being deleted; Chromium's
      // own picker hides them too.
      if (!entry->IsOmitted()) {
        ++count;
      }
    }
    data->profile_count = count;
  }

  FillMemory(*data);

  data->shields_last_7_days = eg::shields::GetDailyBlocked(profile_, 7);
  data->shields_week_total = eg::shields::GetWeekBlocked(profile_);

  const base::ListValue shortcuts = ReadShortcutsPref();
  for (const NtpShortcut& shortcut : ReadShortcuts(shortcuts)) {
    auto tile = eg::mojom::NtpTile::New();
    tile->title = shortcut.title;
    tile->url = shortcut.url;
    data->shortcuts.push_back(std::move(tile));
  }
  data->most_visited = BuildMostVisited(shortcuts);

  FillEngines(*data);

  // Why the service first: it knows about a live Google session cookie; the
  // stored email only says the profile had an account once.
  if (eg::google_account::EgGoogleAccountService* service =
          eg::google_account::EgGoogleAccountService::Get(profile_)) {
    data->google_signed_in = service->HasGoogleSession();
  } else {
    data->google_signed_in = !data->me->email.empty();
  }
  return data;
}

eg::mojom::NtpProfilePtr EgNewTabPageHandler::BuildProfile(Profile* profile) {
  auto out = eg::mojom::NtpProfile::New();
  const base::FilePath& path = profile->GetPath();
  ProfileAttributesEntry* entry =
      profile_manager_ ? profile_manager_->GetProfileAttributesStorage()
                             .GetProfileAttributesWithPath(path)
                       : nullptr;
  if (entry) {
    out->eg_profile_id = entry->GetEgProfileId();
    out->name = base::UTF16ToUTF8(entry->GetLocalProfileName());
  }
  if (local_state_ && !out->eg_profile_id.empty()) {
    const eg::google_account::GoogleAccountMeta meta =
        eg::google_account::ReadGoogleAccountMeta(*local_state_,
                                                  out->eg_profile_id);
    out->email = meta.email;
    // D24: the greeting uses the given name, else the first word of the
    // full name, else nothing (the page then greets without a name).
    out->given_name =
        !meta.given_name.empty() ? meta.given_name : FirstWord(meta.name);
    if (local_state_->FindPreference(pn::kProfiles)) {
      // Why the shared parser: only a valid colour reaches the page, the
      // same one the frame tint uses.
      if (const std::optional<SkColor> color = eg::GetProfileColorFromMeta(
              local_state_->GetDict(pn::kProfiles), out->eg_profile_id)) {
        out->color = base::StringPrintf("#%02X%02X%02X", SkColorGetR(*color),
                                        SkColorGetG(*color),
                                        SkColorGetB(*color));
      }
    }
  }
  out->avatar_data_url = AvatarDataUrl(path);
  out->is_open = HasBrowserWindow(profile);
  return out;
}

void EgNewTabPageHandler::FillMemory(eg::mojom::NewTabPageData& data) {
  eg::memory::EgMemoryPolicy* policy = eg::memory::EgMemoryPolicy::Get();
  if (!policy) {
    // Early startup or no Performance Manager graph: no numbers, only the
    // budget the owner set (the card says "not measured yet").
    data.memory_available = false;
    if (local_state_ && local_state_->FindPreference(pn::kMemoryBudgetMb)) {
      data.memory_budget_mb = static_cast<uint32_t>(
          std::max(0, local_state_->GetInteger(pn::kMemoryBudgetMb)));
    }
    return;
  }
  const eg::memory::EgMemorySnapshot snapshot = policy->GetSnapshot();
  data.memory_available = true;
  data.memory_total_mb = BytesToMb(snapshot.total_bytes);
  data.memory_budget_mb =
      static_cast<uint32_t>(snapshot.budget_bytes / (1024 * 1024));
  // D25: shared = browser + GPU + network + utility processes. The policy's
  // process walk puts every process in total_bytes and the tabs' renderers
  // in the per-profile shares, so the shared part is the difference. An
  // approximation: extension and spare renderers count as shared too (the
  // snapshot has no per-process-type split).
  uint64_t profiles_bytes = 0;
  for (const eg::memory::EgProfileMemory& profile : snapshot.profiles) {
    profiles_bytes += profile.bytes;
  }
  data.memory_shared_mb = BytesToMb(snapshot.total_bytes > profiles_bytes
                                        ? snapshot.total_bytes - profiles_bytes
                                        : 0);
}

void EgNewTabPageHandler::FillEngines(eg::mojom::NewTabPageData& data) const {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (!service || !service->loaded()) {
    return;  // OnTemplateURLServiceChanged() pushes once it has loaded.
  }
  const TemplateURL* current = service->GetDefaultSearchProvider();
  if (current) {
    data.engine_id = EngineIdOf(*current);
  }
  const TemplateURL* google = nullptr;
  const TemplateURL* bing = nullptr;
  for (const TemplateURL* turl : service->GetTemplateURLs()) {
    if (!turl) {
      continue;
    }
    const std::string id = EngineIdOf(*turl);
    // Why prefer the default: a profile may hold two Google entries (the
    // prepopulated one and a user copy); the one in use is the one shown.
    if (id == kGoogleEngineId && (!google || turl == current)) {
      google = turl;
    } else if (id == kBingEngineId && (!bing || turl == current)) {
      bing = turl;
    }
  }
  if (google) {
    data.engines.push_back(MakeEngine(*google));
  }
  if (bing) {
    data.engines.push_back(MakeEngine(*bing));
  }
  if (current && current != google && current != bing) {
    data.engines.push_back(MakeEngine(*current));
  }
}

std::vector<eg::mojom::NtpTilePtr> EgNewTabPageHandler::BuildMostVisited(
    const base::ListValue& shortcuts) const {
  std::vector<eg::mojom::NtpTilePtr> tiles;
  std::vector<std::string> shortcut_urls;
  for (const NtpShortcut& shortcut : ReadShortcuts(shortcuts)) {
    shortcut_urls.push_back(shortcut.url);
  }
  for (const history::MostVisitedURL& visited : most_visited_) {
    if (tiles.size() >= kMaxMostVisited) {
      break;
    }
    // Why http/https only: chrome:// pages, files and extension pages are
    // not sites; TopSites already leaves out blocked URLs.
    if (!visited.url.is_valid() || !visited.url.SchemeIsHTTPOrHTTPS() ||
        std::ranges::contains(shortcut_urls, visited.url.spec())) {
      continue;
    }
    auto tile = eg::mojom::NtpTile::New();
    tile->title = visited.title.empty() ? std::string(visited.url.host())
                                        : base::UTF16ToUTF8(visited.title);
    tile->url = visited.url.spec();
    tiles.push_back(std::move(tile));
  }
  return tiles;
}

const std::string& EgNewTabPageHandler::AvatarDataUrl(
    const base::FilePath& profile_path) {
  auto it = avatar_cache_.find(profile_path);
  if (it == avatar_cache_.end()) {
    it = avatar_cache_
             .emplace(profile_path, eg::google_account::GetAvatarDataUrl(
                                        profile_path, kAvatarSizePx))
             .first;
  }
  return it->second;
}

bool EgNewTabPageHandler::HasShortcutsPref() const {
  return profile_->GetPrefs()->FindPreference(pn::kNtpShortcuts) != nullptr;
}

base::ListValue EgNewTabPageHandler::ReadShortcutsPref() const {
  if (!HasShortcutsPref()) {
    return base::ListValue();
  }
  return profile_->GetPrefs()->GetList(pn::kNtpShortcuts).Clone();
}

void EgNewTabPageHandler::WriteShortcuts(base::ListValue list) {
  profile_->GetPrefs()->SetList(pn::kNtpShortcuts, std::move(list));
}

// ---- Most visited ----

void EgNewTabPageHandler::FetchMostVisited() {
  if (!top_sites_) {
    return;
  }
  // Why a weak pointer: TopSites may answer later, after the page closed.
  top_sites_->GetMostVisitedURLs(base::BindOnce(
      &EgNewTabPageHandler::OnMostVisited, weak_factory_.GetWeakPtr()));
}

void EgNewTabPageHandler::OnMostVisited(
    const history::MostVisitedURLList& urls) {
  most_visited_ = urls;
  if (!most_visited_ready_) {
    // Why no push: the first answer feeds the waiting GetPageData() calls;
    // the page has nothing to update yet.
    AnswerPendingPageData();
    return;
  }
  RequestPush();
}

void EgNewTabPageHandler::AnswerPendingPageData() {
  most_visited_timer_.Stop();
  most_visited_ready_ = true;
  std::vector<GetPageDataCallback> pending;
  pending.swap(pending_page_data_);
  for (GetPageDataCallback& callback : pending) {
    std::move(callback).Run(BuildPageData());
  }
}

// ---- Memory policy ----

void EgNewTabPageHandler::ObserveMemoryPolicy() {
  eg::memory::EgMemoryPolicy* policy = eg::memory::EgMemoryPolicy::Get();
  if (policy == observed_policy_) {
    return;
  }
  // Why not RemoveObserver on the old one: it is gone or was replaced, and
  // may already be freed; it is never touched.
  observed_policy_ = policy;
  if (policy) {
    policy->AddObserver(this);
  }
}

// ---- Push coalescing ----

void EgNewTabPageHandler::RequestPush() {
  push_pending_ = true;
  if (!visible_ || push_timer_.IsRunning()) {
    return;  // Hidden: OnVisibilityChanged() pushes once the tab is shown.
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  if (last_push_.is_null() || now - last_push_ >= kPushInterval) {
    PushNow();
    return;
  }
  push_timer_.Start(FROM_HERE, kPushInterval - (now - last_push_),
                    base::BindOnce(&EgNewTabPageHandler::PushNow,
                                   base::Unretained(this)));
}

void EgNewTabPageHandler::PushNow() {
  // Why wait for the first GetPageData(): a push before it would only race
  // the page's own first load.
  if (!visible_ || !push_pending_ || !page_.is_bound() ||
      !most_visited_ready_) {
    return;
  }
  push_pending_ = false;
  last_push_ = base::TimeTicks::Now();
  page_->OnPageDataChanged(BuildPageData());
}

// ---- Omnibox ----

LocationBar* EgNewTabPageHandler::GetLocationBar() {
  // Same lookup as chrome/browser/ui/search/omnibox_utils.cc: the tab's
  // window, then its location bar.
  content::WebContents* contents = web_contents();
  tabs::TabInterface* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  BrowserWindowInterface* bwi = tab ? tab->GetBrowserWindowInterface() : nullptr;
  BrowserWindow* window = bwi ? BrowserWindow::FromBrowser(bwi) : nullptr;
  return window ? window->GetLocationBar() : nullptr;
}

void EgNewTabPageHandler::OnAppTerminating() {
  browser_observation_.Reset();
}

}  // namespace eg::webui
