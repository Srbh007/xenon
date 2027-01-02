// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon (EG) Chrome import, build 6 (D11): the Google e-mail, name and local
// photo of imported Chrome profiles. Profiles imported before build 6 get
// them once (Local State eg.import.email_backfill_done), matched through
// their EgProfileMeta imported_from. Chrome's folder is only read, never
// written. No network.

#ifndef CHROME_BROWSER_EG_IMPORTER_EG_CHROME_EMAIL_BACKFILL_H_
#define CHROME_BROWSER_EG_IMPORTER_EG_CHROME_EMAIL_BACKFILL_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/values.h"
#include "chrome/browser/eg/importer/eg_chrome_sources.h"
#include "third_party/skia/include/core/SkBitmap.h"

class PrefService;
class Profile;

namespace eg::importer {

// Largest Chrome account picture read, and its largest side in pixels. Why:
// the PNG is another program's file and is decoded in the browser process.
inline constexpr size_t kMaxPictureBytes = 1024 * 1024;
inline constexpr uint32_t kMaxPictureSide = 1024;

// One Xenon profile that gets the Google account of its Chrome profile.
struct BackfillItem {
  BackfillItem();
  BackfillItem(const BackfillItem&);
  BackfillItem& operator=(const BackfillItem&);
  ~BackfillItem();

  std::string eg_profile_id;
  std::string email;
  std::string name;
  std::string given_name;
  // Chrome's local account photo; empty when there is none.
  base::FilePath picture_path;
};

// For each EgProfileMeta in `profiles_meta` (the eg.profiles dict) with an
// imported_from found in `identities` (ReadChromeIdentities()) that has an
// e-mail, and with no google_email yet, the identity to write. Pure.
std::vector<BackfillItem> ComputeBackfill(
    const base::DictValue& profiles_meta,
    const std::map<std::string, ChromeIdentity>& identities);

// True if `png` starts with the PNG signature and an IHDR chunk whose width
// and height are 1 to kMaxPictureSide. Pure.
bool IsAcceptablePng(base::span<const uint8_t> png);

// Reads and decodes Chrome's account picture at `path` (at most
// kMaxPictureBytes, IsAcceptablePng()). A null bitmap on any failure.
// Blocking: call on a MayBlock sequence.
SkBitmap ReadChromePicture(const base::FilePath& path);

// Sets `bitmap` (not null) as the Google avatar of `profile` through
// SetGoogleAvatar() (which keeps an avatar the user picked). UI thread.
void ApplyChromePicture(Profile* profile, const SkBitmap& bitmap);

// Runs the one-time backfill when eg.import.email_backfill_done is false:
// reads Chrome's Local State (and Preferences) on the thread pool, then on
// the UI thread writes the identity of every Xenon profile ComputeBackfill()
// names, sets the pref (also when Chrome is not installed) and applies the
// photos one profile after another (loading a closed profile, or using the
// one already open, e.g. from the picker). At most once per browser run.
// Called at every start, before the profile picker branch. UI thread.
void MaybeBackfillImportedEmails(PrefService* local_state);

}  // namespace eg::importer

#endif  // CHROME_BROWSER_EG_IMPORTER_EG_CHROME_EMAIL_BACKFILL_H_
