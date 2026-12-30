// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/ui/eg_color_mixer.h"

#include "chrome/browser/eg/ui/eg_color_tokens.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"

namespace eg {

void AddEgColorMixer(ui::ColorProvider* provider,
                     const ui::ColorProviderKey& key) {
  // Why only our own ids: this mixer gives native code (frame, toolbar, EG
  // views) the same colours as the EG pages. Restyling Chromium's own ids is
  // done by the feature cards that need it (P2-08), one concern per patch.
  // The user's accent (eg.theme.accent) is a profile pref, not part of the
  // key; it is applied on top by the Appearance card (P2-16).
  const bool dark = key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  ui::ColorMixer& mixer = provider->AddMixer();
  mixer[kColorEgBg] = {dark ? tokens::kDarkBg : tokens::kLightBg};
  mixer[kColorEgSurface] = {dark ? tokens::kDarkSurface
                                 : tokens::kLightSurface};
  mixer[kColorEgSurface2] = {dark ? tokens::kDarkSurface2
                                  : tokens::kLightSurface2};
  mixer[kColorEgBorder] = {dark ? tokens::kDarkBorder : tokens::kLightBorder};
  mixer[kColorEgText] = {dark ? tokens::kDarkText : tokens::kLightText};
  mixer[kColorEgTextMuted] = {dark ? tokens::kDarkTextMuted
                                   : tokens::kLightTextMuted};
  mixer[kColorEgAccent] = {dark ? tokens::kDarkAccent : tokens::kLightAccent};
  mixer[kColorEgOnAccent] = {dark ? tokens::kDarkOnAccent
                                  : tokens::kLightOnAccent};
  mixer[kColorEgFocus] = {dark ? tokens::kDarkFocus : tokens::kLightFocus};
  mixer[kColorEgSuccess] = {dark ? tokens::kDarkSuccess
                                 : tokens::kLightSuccess};
  mixer[kColorEgWarning] = {dark ? tokens::kDarkWarning
                                 : tokens::kLightWarning};
  mixer[kColorEgDanger] = {dark ? tokens::kDarkDanger : tokens::kLightDanger};
  mixer[kColorEgSleeping] = {dark ? tokens::kDarkSleeping
                                  : tokens::kLightSleeping};
}

}  // namespace eg
