// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/google_account/eg_google_account_avatar.h"

#include <algorithm>

#include "base/files/file_path.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/webui/web_ui_util.h"
#include "ui/gfx/image/image.h"

namespace eg::google_account {

namespace {

// Keeps a bad caller from asking for a huge placeholder bitmap.
constexpr int kMinSizePx = 16;
constexpr int kMaxSizePx = 512;

}  // namespace

std::string GetAvatarDataUrl(const base::FilePath& profile_path, int size_px) {
  if (!g_browser_process || !g_browser_process->profile_manager()) {
    return std::string();
  }
  const ProfileAttributesEntry* const entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile_path);
  if (!entry) {
    return std::string();
  }
  const gfx::Image image =
      entry->GetAvatarIcon(std::clamp(size_px, kMinSizePx, kMaxSizePx));
  if (image.IsEmpty()) {
    return std::string();
  }
  const SkBitmap* const bitmap = image.ToSkBitmap();
  if (!bitmap || bitmap->drawsNothing()) {
    return std::string();
  }
  return ::webui::GetBitmapDataUrl(*bitmap);
}

}  // namespace eg::google_account
