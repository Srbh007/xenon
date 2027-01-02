// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_google_account_service.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/google_account/eg_google_account_service_factory.h"
#include "chrome/browser/eg/google_account/eg_google_avatar_setter.h"
#include "chrome/browser/eg/google_account/eg_list_accounts_parser.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/load_flags.h"
#include "net/cookies/cookie_change_dispatcher.h"
#include "net/cookies/cookie_options.h"
#include "net/cookies/cookie_partition_key_collection.h"
#include "net/cookies/site_for_cookies.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace eg::google_account {

namespace {

constexpr char kGoogleAccountsUrl[] = "https://accounts.google.com/";
constexpr char kListAccountsUrl[] =
    "https://accounts.google.com/ListAccounts?json=standard&source="
    "ChromiumBrowser";

// Google session cookies (on .google.com): one of them means "signed in".
constexpr std::array<std::string_view, 3> kSessionCookieNames = {
    "SID", "__Secure-1PSID", "__Secure-3PSID"};

// B6-D10 timings and limits.
constexpr base::TimeDelta kSignInDebounce = base::Seconds(5);
constexpr base::TimeDelta kRecheckAfter = base::Hours(24);
constexpr base::TimeDelta kRequestTimeout = base::Seconds(15);
constexpr size_t kMaxListAccountsBytes = 64 * 1024;
constexpr size_t kMaxPhotoBytes = 1024 * 1024;
// Decoded bitmap limit: 256 x 256 x 4 bytes needs 256 KiB; Google may send
// a larger photo, the decoder shrinks it to fit.
constexpr uint64_t kMaxDecodedPhotoBytes = 4 * 1024 * 1024;

constexpr net::NetworkTrafficAnnotationTag kListAccountsAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_google_account_list", R"(
        semantics {
          sender: "Xenon Google account"
          description:
            "Reads which Google account the profile is signed in to on the "
            "web (name, email, photo URL), so Xenon can show it on the "
            "profile, without Chrome sign-in or an API key."
          trigger:
            "A Google session cookie is added to the profile (a web "
            "sign-in), at most once a day at start while such a cookie "
            "exists, and when the user turns the setting on."
          internal {
            contacts {
              owners: "xenon-team"
            }
          }
          user_data {
            type: CREDENTIALS
          }
          data:
            "The profile's own Google cookies, as when the user opens "
            "accounts.google.com. Nothing else."
          destination: GOOGLE_OWNED_SERVICE
          legacy_api_url: "https://accounts.google.com/ListAccounts"
          last_reviewed: "2027-01-02"
        }
        policy {
          cookies_allowed: YES
          cookies_store: "user"
          setting:
            "Settings > Xenon > 'Use my Google account name and photo' "
            "(on by default). No request without a Google session cookie."
          policy_exception_justification: "Not implemented."
        })");

constexpr net::NetworkTrafficAnnotationTag kPhotoAnnotation =
    net::DefineNetworkTrafficAnnotation("eg_google_account_photo", R"(
        semantics {
          sender: "Xenon Google account"
          description:
            "Downloads the profile photo of the profile's Google account "
            "(the URL ListAccounts named) to use it as the profile avatar."
          trigger:
            "After ListAccounts returns a new photo URL, or the profile has "
            "no photo yet, unless the user picked their own avatar."
          internal {
            contacts {
              owners: "xenon-team"
            }
          }
          user_data {
            type: NONE
          }
          data: "None: the photo URL only, no cookies."
          destination: GOOGLE_OWNED_SERVICE
          legacy_api_url: "https://lh3.googleusercontent.com"
          last_reviewed: "2027-01-02"
        }
        policy {
          cookies_allowed: NO
          setting:
            "Settings > Xenon > 'Use my Google account name and photo' "
            "(on by default)."
          policy_exception_justification: "Not implemented."
        })");

bool IsSessionCookieName(std::string_view name) {
  for (std::string_view session_name : kSessionCookieNames) {
    if (name == session_name) {
      return true;
    }
  }
  return false;
}

ProfileAttributesEntry* FindEntry(const base::FilePath& profile_path) {
  if (!g_browser_process || !g_browser_process->profile_manager()) {
    return nullptr;
  }
  return g_browser_process->profile_manager()
      ->GetProfileAttributesStorage()
      .GetProfileAttributesWithPath(profile_path);
}

}  // namespace

EgGoogleAccountService::Observer::~Observer() = default;

EgGoogleAccountService::EgGoogleAccountService(Profile* profile)
    : profile_(profile), profile_path_(profile->GetPath()) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  pref_registrar_.Init(profile_->GetPrefs());
  pref_registrar_.Add(
      pref_names::kGoogleAccountEnabled,
      base::BindRepeating(&EgGoogleAccountService::OnEnabledChanged,
                          base::Unretained(this)));
  if (g_browser_process && g_browser_process->profile_manager()) {
    storage_observation_.Observe(
        &g_browser_process->profile_manager()->GetProfileAttributesStorage());
  }

  // Why read the avatar now: ProfileManager adds the attributes entry of a
  // new profile after its services; for such a profile the first avatar
  // notification sets the baseline instead.
  last_avatar_state_ = ReadAvatarState();
  PrefService* const local_state = GetLocalState();
  const ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  if (local_state && entry) {
    const std::string id = entry->GetEgProfileId();
    // Why: a custom photo from before build 6, or one Xenon did not set, is
    // the user's own; B6-D10 never replaces it.
    if (entry->IsUsingCustomAvatar() &&
        GetMetaString(*local_state, id, kAvatarSourceKey).empty()) {
      SetMetaString(*local_state, id, kAvatarSourceKey, kAvatarSourceUser);
    }
  }

  // The cookie check is local (no network); it also answers the sign-in
  // prompt (B6-D11) when the setting is off.
  CheckSessionCookies(AfterCookieCheck::kRefreshIfStale);
  if (IsEnabled()) {
    StartListening();
  }
}

EgGoogleAccountService::~EgGoogleAccountService() = default;

// static
EgGoogleAccountService* EgGoogleAccountService::Get(Profile* profile) {
  return EgGoogleAccountServiceFactory::GetForProfile(profile);
}

void EgGoogleAccountService::Shutdown() {
  StopListening();
  storage_observation_.Reset();
  pref_registrar_.RemoveAll();
  session_waiters_.clear();
  weak_factory_.InvalidateWeakPtrs();
}

void EgGoogleAccountService::RefreshNow() {
  if (!IsEnabled()) {
    return;
  }
  if (has_session_.value_or(false)) {
    StartListAccounts();
    return;
  }
  if (!has_session_.has_value()) {
    CheckSessionCookies(AfterCookieCheck::kRefreshIfSession);
  }
}

bool EgGoogleAccountService::HasGoogleSession() const {
  return has_session_.value_or(false);
}

void EgGoogleAccountService::WhenSessionKnown(base::OnceClosure done) {
  if (has_session_.has_value()) {
    std::move(done).Run();
    return;
  }
  session_waiters_.push_back(std::move(done));
  if (!cookie_check_running_) {
    CheckSessionCookies(AfterCookieCheck::kNothing);
  }
}

bool EgGoogleAccountService::ShouldPromptSignIn() const {
  if (!has_session_.has_value() || *has_session_) {
    return false;
  }
  PrefService* const local_state = GetLocalState();
  const std::string id = GetEgProfileId();
  if (!local_state || id.empty()) {
    return false;
  }
  const GoogleAccountMeta meta = ReadGoogleAccountMeta(*local_state, id);
  return !meta.signin_prompted && !meta.email.empty() &&
         !GetMetaString(*local_state, id, kImportedFromKey).empty();
}

void EgGoogleAccountService::MarkSignInPrompted() {
  PrefService* const local_state = GetLocalState();
  if (local_state) {
    SetMetaBool(*local_state, GetEgProfileId(), kSigninPromptedKey, true);
  }
}

std::string EgGoogleAccountService::GetSignInUrl() const {
  PrefService* const local_state = GetLocalState();
  if (!local_state) {
    return std::string();
  }
  return BuildServiceLoginUrl(
      GetMetaString(*local_state, GetEgProfileId(), kGoogleEmailKey));
}

void EgGoogleAccountService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void EgGoogleAccountService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

bool EgGoogleAccountService::IsEnabled() const {
  return profile_->GetPrefs()->GetBoolean(pref_names::kGoogleAccountEnabled);
}

void EgGoogleAccountService::OnEnabledChanged() {
  if (!IsEnabled()) {
    StopListening();
    return;
  }
  StartListening();
  CheckSessionCookies(AfterCookieCheck::kRefreshIfSession);
}

void EgGoogleAccountService::StartListening() {
  if (cookie_receiver_.is_bound()) {
    return;
  }
  network::mojom::CookieManager* const cookie_manager =
      profile_->GetDefaultStoragePartition()
          ->GetCookieManagerForBrowserProcess();
  if (!cookie_manager) {
    return;
  }
  cookie_manager->AddCookieChangeListener(
      GURL(kGoogleAccountsUrl), /*name=*/std::nullopt,
      cookie_receiver_.BindNewPipeAndPassRemote());
  cookie_receiver_.set_disconnect_handler(
      base::BindOnce(&EgGoogleAccountService::OnCookieListenerDisconnected,
                     base::Unretained(this)));
}

void EgGoogleAccountService::StopListening() {
  cookie_receiver_.reset();
  refresh_timer_.Stop();
  list_loader_.reset();
  photo_loader_.reset();
}

void EgGoogleAccountService::OnCookieListenerDisconnected() {
  // Why: the network service restarted; listen on the new one.
  cookie_receiver_.reset();
  if (IsEnabled()) {
    StartListening();
  }
}

void EgGoogleAccountService::OnCookieChange(
    const net::CookieChangeInfo& change) {
  if (!IsSessionCookieName(change.cookie.Name())) {
    return;
  }
  switch (change.cause) {
    case net::CookieChangeCause::INSERTED: {
      const bool had_session = has_session_.value_or(false);
      has_session_ = true;
      // Why only without a session before: Google also re-sets its cookies
      // while signed in; only a sign-in (B6-D10) is worth a ListAccounts.
      if (!had_session) {
        // Why a debounce: a sign-in sets the three session cookies and more
        // in one burst; one ListAccounts after it is enough.
        refresh_timer_.Start(
            FROM_HERE, kSignInDebounce,
            base::BindOnce(&EgGoogleAccountService::RefreshNow,
                           weak_factory_.GetWeakPtr()));
      }
      return;
    }
    case net::CookieChangeCause::OVERWRITE:
    case net::CookieChangeCause::INSERTED_NO_CHANGE_OVERWRITE:
    case net::CookieChangeCause::INSERTED_NO_VALUE_CHANGE_OVERWRITE:
      // The cookie is replaced, not gone.
      return;
    case net::CookieChangeCause::EXPLICIT:
    case net::CookieChangeCause::UNKNOWN_DELETION:
    case net::CookieChangeCause::EXPIRED:
    case net::CookieChangeCause::EVICTED:
    case net::CookieChangeCause::EXPIRED_OVERWRITE:
      // A sign-out or expiry: learn whether any session cookie is left.
      CheckSessionCookies(AfterCookieCheck::kNothing);
      return;
  }
}

void EgGoogleAccountService::CheckSessionCookies(AfterCookieCheck after) {
  network::mojom::CookieManager* const cookie_manager =
      profile_->GetDefaultStoragePartition()
          ->GetCookieManagerForBrowserProcess();
  if (!cookie_manager) {
    return;
  }
  cookie_check_running_ = true;
  cookie_manager->GetCookieList(
      GURL(kGoogleAccountsUrl), net::CookieOptions::MakeAllInclusive(),
      net::CookiePartitionKeyCollection(),
      base::BindOnce(&EgGoogleAccountService::OnSessionCookies,
                     weak_factory_.GetWeakPtr(), after));
}

void EgGoogleAccountService::OnSessionCookies(
    AfterCookieCheck after,
    const net::CookieAccessResultList& cookies,
    const net::CookieAccessResultList& excluded) {
  cookie_check_running_ = false;
  bool found = false;
  for (const net::CookieWithAccessResult& cookie : cookies) {
    if (IsSessionCookieName(cookie.cookie.Name())) {
      found = true;
      break;
    }
  }
  has_session_ = found;
  VLOG(1) << "EG Google account: session cookie " << (found ? "yes" : "no");

  std::vector<base::OnceClosure> waiters;
  waiters.swap(session_waiters_);
  for (base::OnceClosure& waiter : waiters) {
    std::move(waiter).Run();
  }

  if (!found || !IsEnabled() || after == AfterCookieCheck::kNothing) {
    return;
  }
  if (after == AfterCookieCheck::kRefreshIfStale) {
    PrefService* const local_state = GetLocalState();
    if (!local_state) {
      return;
    }
    const base::Time checked_at =
        ReadGoogleAccountMeta(*local_state, GetEgProfileId()).checked_at;
    if (!checked_at.is_null() &&
        base::Time::Now() - checked_at < kRecheckAfter &&
        checked_at <= base::Time::Now()) {
      return;
    }
  }
  StartListAccounts();
}

void EgGoogleAccountService::StartListAccounts() {
  if (list_loader_ || !IsEnabled()) {
    return;
  }
  // Why: a temporary profile gets no Google account data (its entry may
  // have been added after the factory looked).
  const ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  if (!entry || entry->IsEphemeral()) {
    return;
  }
  refresh_timer_.Stop();
  const GURL url(kListAccountsUrl);
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = "GET";
  // Why include: ListAccounts answers from the profile's own Google cookies,
  // sent first-party as when the user opens accounts.google.com.
  request->credentials_mode = network::mojom::CredentialsMode::kInclude;
  request->site_for_cookies = net::SiteForCookies::FromUrl(url);
  request->request_initiator = url::Origin::Create(url);
  request->load_flags = net::LOAD_DISABLE_CACHE;
  list_loader_ = network::SimpleURLLoader::Create(std::move(request),
                                                  kListAccountsAnnotation);
  list_loader_->SetTimeoutDuration(kRequestTimeout);
  list_loader_->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&EgGoogleAccountService::OnListAccountsDone,
                     weak_factory_.GetWeakPtr()),
      kMaxListAccountsBytes);
}

void EgGoogleAccountService::OnListAccountsDone(
    std::optional<std::string> body) {
  list_loader_.reset();
  // Failures keep the old data; the next trigger tries again (B6-D10).
  if (!body) {
    VLOG(1) << "EG Google account: ListAccounts failed";
    return;
  }
  PrefService* const local_state = GetLocalState();
  ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  if (!local_state || !entry) {
    return;
  }
  const std::string id = entry->GetEgProfileId();
  if (id.empty()) {
    return;
  }
  SetCheckedAt(*local_state, id, base::Time::Now());
  const std::optional<ListedGoogleAccount> account =
      ParseFirstListedAccount(*body);
  if (!account) {
    return;
  }

  const GoogleAccountMeta old_meta = ReadGoogleAccountMeta(*local_state, id);
  // Why keep the given name only for the same email: it came from the
  // Chrome import of that account; ListAccounts has none.
  const std::string given_name =
      old_meta.email == account->email ? old_meta.given_name : std::string();
  WriteGoogleIdentity(*local_state, id, account->email, account->name,
                      given_name);
  const bool photo_changed = old_meta.photo_url != account->photo_url;
  SetMetaString(*local_state, id, kGooglePhotoUrlKey, account->photo_url);

  // B6-D10: the name only while the profile still has a default name, so an
  // imported or renamed profile keeps its own.
  if (!account->name.empty() && entry->IsUsingDefaultName()) {
    entry->SetLocalProfileName(base::UTF8ToUTF16(account->name),
                               /*is_default_name=*/false);
  }

  if (old_meta.email != account->email || old_meta.name != account->name ||
      photo_changed) {
    NotifyChanged();
  }

  if (account->photo_url.empty() ||
      GetMetaString(*local_state, id, kAvatarSourceKey) == kAvatarSourceUser) {
    return;
  }
  if (photo_changed || !entry->IsUsingCustomAvatar()) {
    StartPhotoDownload(account->photo_url);
  }
}

void EgGoogleAccountService::StartPhotoDownload(const std::string& photo_url) {
  if (photo_loader_) {
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(photo_url);
  request->method = "GET";
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  photo_loader_ =
      network::SimpleURLLoader::Create(std::move(request), kPhotoAnnotation);
  photo_loader_->SetTimeoutDuration(kRequestTimeout);
  photo_loader_->DownloadToString(
      profile_->GetDefaultStoragePartition()
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&EgGoogleAccountService::OnPhotoDownloaded,
                     weak_factory_.GetWeakPtr(), photo_url),
      kMaxPhotoBytes);
}

void EgGoogleAccountService::OnPhotoDownloaded(
    const std::string& photo_url,
    std::optional<std::string> body) {
  photo_loader_.reset();
  if (!body || body->empty()) {
    VLOG(1) << "EG Google account: photo download failed";
    return;
  }
  // Why the isolated decoder: the bytes come from the network; they are
  // decoded in the sandboxed data decoder, never in the browser process.
  data_decoder::DecodeImageIsolated(
      base::as_byte_span(*body), data_decoder::mojom::ImageCodec::kDefault,
      /*shrink_to_fit=*/true, kMaxDecodedPhotoBytes,
      /*desired_image_frame_size=*/gfx::Size(),
      base::BindOnce(&EgGoogleAccountService::OnPhotoDecoded,
                     weak_factory_.GetWeakPtr(), photo_url));
}

void EgGoogleAccountService::OnPhotoDecoded(const std::string& photo_url,
                                            const SkBitmap& bitmap) {
  if (bitmap.isNull() || bitmap.drawsNothing()) {
    VLOG(1) << "EG Google account: photo did not decode";
    return;
  }
  PrefService* const local_state = GetLocalState();
  const std::string id = GetEgProfileId();
  if (!local_state || id.empty() || !IsEnabled()) {
    return;
  }
  // Why check again: the account or the user's choice may have changed while
  // the photo was on its way.
  if (GetMetaString(*local_state, id, kGooglePhotoUrlKey) != photo_url ||
      GetMetaString(*local_state, id, kAvatarSourceKey) == kAvatarSourceUser) {
    return;
  }
  SetGoogleAvatar(profile_, gfx::Image::CreateFrom1xBitmap(bitmap));
}

void EgGoogleAccountService::OnProfileAvatarChanged(
    const base::FilePath& profile_path) {
  CheckAvatarChange(profile_path);
}

void EgGoogleAccountService::OnProfileHighResAvatarLoaded(
    const base::FilePath& profile_path) {
  CheckAvatarChange(profile_path);
}

std::optional<EgGoogleAccountService::AvatarState>
EgGoogleAccountService::ReadAvatarState() const {
  const ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  if (!entry) {
    return std::nullopt;
  }
  AvatarState state;
  state.icon_index = entry->GetAvatarIconIndex();
  state.using_default = entry->IsUsingDefaultAvatar();
  state.using_custom = entry->IsUsingCustomAvatar();
  return state;
}

void EgGoogleAccountService::CheckAvatarChange(
    const base::FilePath& profile_path) {
  if (profile_path != profile_path_) {
    return;
  }
  const ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  PrefService* const local_state = GetLocalState();
  const std::optional<AvatarState> now = ReadAvatarState();
  if (!entry || !local_state || !now) {
    return;
  }
  const std::optional<AvatarState> before = last_avatar_state_;
  last_avatar_state_ = now;
  const std::string id = entry->GetEgProfileId();

  // The custom picture, when loaded. Asking for it starts the load, whose
  // end notifies OnProfileHighResAvatarLoaded.
  const gfx::Image* const custom =
      now->using_custom ? entry->GetCustomAvatarPicture() : nullptr;

  // Our own write (SetGoogleAvatar): its notifications are ours until the
  // picture with the token's hash shows, which ends the write.
  if (const PendingAvatarWrite* token = FindPendingAvatarWrite(profile_path_)) {
    if (custom && HashAvatarPng(*custom) == token->png_sha256) {
      ClearPendingAvatarWrite(profile_path_);
    }
    return;
  }

  const std::string source = GetMetaString(*local_state, id, kAvatarSourceKey);
  if (source == kAvatarSourceUser) {
    return;
  }
  // No baseline yet (a new profile's entry came after the service).
  if (!before) {
    return;
  }
  bool user_change = *before != *now;
  if (!user_change && source == kAvatarSourceGoogle && custom) {
    const std::string ours =
        GetMetaString(*local_state, id, kGoogleAvatarSha256Key);
    user_change = !ours.empty() && HashAvatarPng(*custom) != ours;
  }
  if (user_change) {
    VLOG(1) << "EG Google account: avatar changed by the user";
    SetMetaString(*local_state, id, kAvatarSourceKey, kAvatarSourceUser);
  }
}

std::string EgGoogleAccountService::GetEgProfileId() const {
  const ProfileAttributesEntry* const entry = FindEntry(profile_path_);
  return entry ? entry->GetEgProfileId() : std::string();
}

PrefService* EgGoogleAccountService::GetLocalState() const {
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

void EgGoogleAccountService::NotifyChanged() {
  for (Observer& observer : observers_) {
    observer.OnGoogleAccountChanged();
  }
}

}  // namespace eg::google_account
