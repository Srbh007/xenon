// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/profiles/eg_profile_color.h"

#include <cstdint>
#include <string>

#include "base/check_op.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/ui/eg_color_tokens.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/prefs/pref_service.h"
#include "ui/gfx/color_utils.h"

namespace eg {

namespace {

// EgProfileMeta field names (architecture 4.1).
constexpr char kColorKey[] = "color";

}  // namespace

std::optional<SkColor> ParseProfileColor(std::string_view hex) {
  if (hex.size() != 7 || hex[0] != '#') {
    return std::nullopt;
  }
  // Why check each digit: HexStringToUInt also takes a "0x" or "+" prefix.
  for (char c : hex.substr(1)) {
    if (!base::IsHexDigit(c)) {
      return std::nullopt;
    }
  }
  uint32_t rgb = 0;
  if (!base::HexStringToUInt(hex.substr(1), &rgb)) {
    return std::nullopt;
  }
  return SkColorSetRGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

std::optional<SkColor> GetProfileColorFromMeta(const base::DictValue& profiles,
                                               std::string_view eg_profile_id) {
  if (eg_profile_id.empty()) {
    return std::nullopt;
  }
  const base::DictValue* meta = profiles.FindDict(eg_profile_id);
  if (!meta) {
    return std::nullopt;
  }
  const std::string* color = meta->FindString(kColorKey);
  if (!color) {
    return std::nullopt;
  }
  return ParseProfileColor(*color);
}

std::optional<SkColor> GetProfileColor(const Profile* profile) {
  // Why not for off-the-record: incognito and guest windows keep Chromium's
  // own look, so they are never mistaken for the profile they came from.
  if (!profile || profile->IsOffTheRecord() || profile->IsGuestSession() ||
      !g_browser_process) {
    return std::nullopt;
  }
  ProfileManager* const profile_manager = g_browser_process->profile_manager();
  PrefService* const local_state = g_browser_process->local_state();
  if (!profile_manager || !local_state) {
    return std::nullopt;
  }
  const ProfileAttributesEntry* const entry =
      profile_manager->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile->GetPath());
  if (!entry) {
    return std::nullopt;
  }
  return GetProfileColorFromMeta(local_state->GetDict(pref_names::kProfiles),
                                 entry->GetEgProfileId());
}

SkColor GetReadableTextColor(SkColor background) {
  // Why compare only against opaque colours: the frame and the name pill are
  // painted opaque, and GetContrastRatio ignores alpha.
  const SkColor opaque = SkColorSetA(background, SK_AlphaOPAQUE);
  const float light = color_utils::GetContrastRatio(opaque, SK_ColorWHITE);
  const float dark = color_utils::GetContrastRatio(opaque, tokens::kLightText);
  const SkColor text = light >= dark ? SK_ColorWHITE : tokens::kLightText;
  DCHECK_GE(color_utils::GetContrastRatio(opaque, text), 3.0f);
  return text;
}

}  // namespace eg
