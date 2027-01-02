// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/importer/eg_chrome_email_backfill.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/scoped_blocking_call.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/google_account/eg_google_account_meta.h"
#include "chrome/browser/eg/google_account/eg_google_avatar_setter.h"
#include "chrome/browser/eg/importer/eg_chrome_import_meta.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/common/importer/chrome_importer_utils.h"
#include "chrome/common/importer/importer_constants.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_thread.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/image/image.h"

namespace eg::importer {

BackfillItem::BackfillItem() = default;
BackfillItem::BackfillItem(const BackfillItem&) = default;
BackfillItem& BackfillItem::operator=(const BackfillItem&) = default;
BackfillItem::~BackfillItem() = default;

namespace {

// Why a process flag next to the pref: the startup hook
// (StartupBrowserCreator::LaunchBrowserForLastProfiles) runs for every
// command line, and a second run must not start while the first reads.
bool g_backfill_started = false;

constexpr base::TaskTraits kBackfillTraits = {
    base::MayBlock(), base::TaskPriority::BEST_EFFORT,
    base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN};

// The 8-byte PNG signature, then the IHDR chunk (length, "IHDR", width,
// height, big-endian).
constexpr std::array<uint8_t, 8> kPngSignature = {0x89, 'P',  'N',  'G',
                                                  0x0D, 0x0A, 0x1A, 0x0A};
constexpr size_t kPngHeaderBytes = 24;

uint32_t ReadBigEndian32(base::span<const uint8_t> bytes, size_t offset) {
  return (static_cast<uint32_t>(bytes[offset]) << 24) |
         (static_cast<uint32_t>(bytes[offset + 1]) << 16) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 8) |
         static_cast<uint32_t>(bytes[offset + 3]);
}

// Chrome's identities, read on the thread pool. Empty when Chrome is not
// installed.
std::map<std::string, ChromeIdentity> ReadIdentitiesOnDisk() {
  const base::FilePath user_data_dir = GetChromeUserDataFolder();
  if (user_data_dir.empty()) {
    return {};
  }
  return ReadChromeIdentities(
      user_data_dir.AppendASCII(kChromeLocalStateFile));
}

// One photo still to apply.
struct PictureJob {
  base::FilePath picture_path;
  base::FilePath profile_path;
};

void ApplyNextPicture(std::vector<PictureJob> jobs);

void ReleaseKeepAlive(std::unique_ptr<ScopedProfileKeepAlive> keep_alive) {}

void OnBackfillProfileLoaded(std::vector<PictureJob> jobs,
                             SkBitmap bitmap,
                             Profile* profile) {
  if (profile && !g_browser_process->IsShuttingDown()) {
    // Why a keep-alive: it clears Chromium's wait-for-first-window hold, so
    // a profile loaded only for its photo unloads again once it is released
    // (next task, after the avatar write was queued).
    auto keep_alive = std::make_unique<ScopedProfileKeepAlive>(
        profile, ProfileKeepAliveOrigin::kProfileCreationFlow);
    ApplyChromePicture(profile, bitmap);
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ReleaseKeepAlive, std::move(keep_alive)));
  }
  ApplyNextPicture(std::move(jobs));
}

void OnBackfillPictureRead(std::vector<PictureJob> jobs,
                           base::FilePath profile_path,
                           SkBitmap bitmap) {
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (bitmap.isNull() || !profile_manager ||
      g_browser_process->IsShuttingDown()) {
    ApplyNextPicture(std::move(jobs));
    return;
  }
  // Why no keep-alive for a loaded profile: adding and dropping one would
  // clear Chromium's first-window hold and could unload a windowless profile
  // someone else holds (the picker opening it, a locked profile).
  if (Profile* loaded = profile_manager->GetProfileByPath(profile_path)) {
    ApplyChromePicture(loaded, bitmap);
    ApplyNextPicture(std::move(jobs));
    return;
  }
  // Why bind the rest of the queue: one profile loads at a time. The
  // callback also runs (with nullptr) when the profile is gone.
  profile_manager->LoadProfileByPath(
      profile_path, /*incognito=*/false,
      base::BindOnce(&OnBackfillProfileLoaded, std::move(jobs),
                     std::move(bitmap)));
}

// Applies the photos one after another, so at most one extra profile is
// loaded at a time.
void ApplyNextPicture(std::vector<PictureJob> jobs) {
  if (jobs.empty() || g_browser_process->IsShuttingDown()) {
    return;
  }
  PictureJob job = std::move(jobs.back());
  jobs.pop_back();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBackfillTraits,
      base::BindOnce(&ReadChromePicture, job.picture_path),
      base::BindOnce(&OnBackfillPictureRead, std::move(jobs),
                     job.profile_path));
}

void OnIdentitiesRead(std::map<std::string, ChromeIdentity> identities) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  PrefService* local_state = g_browser_process->local_state();
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!local_state || !profile_manager ||
      g_browser_process->IsShuttingDown()) {
    // Why no pref here: nothing was written; the next start tries again.
    g_backfill_started = false;
    return;
  }
  // Copy: WriteGoogleIdentity() changes the dict being read.
  const base::DictValue meta =
      local_state->GetDict(pref_names::kProfiles).Clone();
  std::vector<BackfillItem> items = ComputeBackfill(meta, identities);

  // Only live profiles: the meta of a deleted profile may linger.
  std::map<std::string, base::FilePath> live_paths;
  for (ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    if (!entry->GetEgProfileId().empty() &&
        !IsProfileDirectoryMarkedForDeletion(entry->GetPath())) {
      live_paths.emplace(entry->GetEgProfileId(), entry->GetPath());
    }
  }
  std::vector<PictureJob> jobs;
  for (const BackfillItem& item : items) {
    auto live = live_paths.find(item.eg_profile_id);
    if (live == live_paths.end()) {
      continue;
    }
    google_account::WriteGoogleIdentity(*local_state, item.eg_profile_id,
                                        item.email, item.name,
                                        item.given_name);
    if (!item.picture_path.empty()) {
      jobs.push_back({item.picture_path, live->second});
    }
  }
  // Why set even with nothing found: Chrome may not be installed, and the
  // backfill is only for profiles imported before build 6.
  local_state->SetBoolean(pref_names::kImportEmailBackfillDone, true);
  ApplyNextPicture(std::move(jobs));
}

}  // namespace

std::vector<BackfillItem> ComputeBackfill(
    const base::DictValue& profiles_meta,
    const std::map<std::string, ChromeIdentity>& identities) {
  std::vector<BackfillItem> items;
  for (const auto [eg_profile_id, value] : profiles_meta) {
    const base::DictValue* meta = value.GetIfDict();
    if (!meta || eg_profile_id.empty()) {
      continue;
    }
    const std::string* imported_from = meta->FindString(kImportedFromKey);
    if (!imported_from || imported_from->empty()) {
      continue;
    }
    const std::string* email =
        meta->FindString(google_account::kGoogleEmailKey);
    if (email && !email->empty()) {
      continue;
    }
    auto identity = identities.find(*imported_from);
    if (identity == identities.end() || identity->second.email.empty()) {
      continue;
    }
    BackfillItem item;
    item.eg_profile_id = eg_profile_id;
    item.email = identity->second.email;
    item.name = identity->second.name;
    item.given_name = identity->second.given_name;
    item.picture_path = identity->second.picture_path;
    items.push_back(std::move(item));
  }
  return items;
}

bool IsAcceptablePng(base::span<const uint8_t> png) {
  if (png.size() < kPngHeaderBytes ||
      !std::ranges::equal(png.first(kPngSignature.size()), kPngSignature)) {
    return false;
  }
  if (png[12] != 'I' || png[13] != 'H' || png[14] != 'D' || png[15] != 'R') {
    return false;
  }
  const uint32_t width = ReadBigEndian32(png, 16);
  const uint32_t height = ReadBigEndian32(png, 20);
  return width >= 1 && height >= 1 && width <= kMaxPictureSide &&
         height <= kMaxPictureSide;
}

SkBitmap ReadChromePicture(const base::FilePath& path) {
  base::ScopedBlockingCall scoped_blocking_call(FROM_HERE,
                                                base::BlockingType::MAY_BLOCK);
  std::string data;
  if (path.empty() ||
      !base::ReadFileToStringWithMaxSize(path, &data, kMaxPictureBytes)) {
    return SkBitmap();
  }
  const base::span<const uint8_t> bytes = base::as_byte_span(data);
  if (!IsAcceptablePng(bytes)) {
    return SkBitmap();
  }
  return gfx::PNGCodec::Decode(bytes);
}

void ApplyChromePicture(Profile* profile, const SkBitmap& bitmap) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!profile || bitmap.isNull()) {
    return;
  }
  google_account::SetGoogleAvatar(profile,
                                  gfx::Image::CreateFrom1xBitmap(bitmap));
}

void MaybeBackfillImportedEmails(PrefService* local_state) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  if (!local_state || g_backfill_started ||
      local_state->GetBoolean(pref_names::kImportEmailBackfillDone)) {
    return;
  }
  g_backfill_started = true;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kBackfillTraits, base::BindOnce(&ReadIdentitiesOnDisk),
      base::BindOnce(&OnIdentitiesRead));
}

}  // namespace eg::importer
