// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_EG_PROFILES_EG_PROFILE_COLOR_H_
#define CHROME_BROWSER_EG_PROFILES_EG_PROFILE_COLOR_H_

#include <optional>
#include <string_view>

#include "base/values.h"
#include "third_party/skia/include/core/SkColor.h"

class Profile;

namespace eg {

// Parses "#RRGGBB" (case-insensitive). Anything else gives nullopt.
std::optional<SkColor> ParseProfileColor(std::string_view hex);

// The colour stored for `eg_profile_id` in the eg.profiles dict
// (EgProfileMeta.color), or nullopt when the id, its dict or a valid colour
// is missing.
std::optional<SkColor> GetProfileColorFromMeta(const base::DictValue& profiles,
                                               std::string_view eg_profile_id);

// The EgProfileMeta colour of `profile`, read from Local State through the
// profile's eg_profile_id. nullopt for off-the-record and guest profiles,
// profiles without an attributes entry, and profiles with no colour, so the
// caller keeps Chromium's own colours.
std::optional<SkColor> GetProfileColor(const Profile* profile);

// White or the dark text token, whichever contrasts more with `background`.
// Either one reaches at least 4.2:1 for any opaque background, more than the
// 3:1 the profile colour needs against its text (architecture 4.1).
SkColor GetReadableTextColor(SkColor background);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_PROFILES_EG_PROFILE_COLOR_H_
