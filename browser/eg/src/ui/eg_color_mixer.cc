// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/ui/eg_color_mixer.h"

#include <optional>

#include "chrome/browser/eg/ui/eg_color_tokens.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"
#include "ui/gfx/color_utils.h"

namespace eg {

namespace {

// One theme's token colours, so the light and dark mapping below is written
// once (design/tokens.json via eg_color_tokens.h).
struct Palette {
  SkColor bg;
  SkColor surface;
  SkColor surface2;
  SkColor border;
  SkColor border_strong;
  SkColor text;
  SkColor text_muted;
  SkColor text_subtle;
  SkColor accent;
  SkColor accent2;
  SkColor accent_text;
  SkColor on_accent;
  SkColor focus;
  SkColor success;
  SkColor warning;
  SkColor danger;
  SkColor sleeping;
  SkColor hover;
  // The hover fill painted on the frame, as an opaque colour: tab
  // backgrounds must be opaque.
  SkColor hover_opaque;
};

constexpr Palette kLight = {
    .bg = tokens::kLightBg,
    .surface = tokens::kLightSurface,
    .surface2 = tokens::kLightSurface2,
    .border = tokens::kLightBorder,
    .border_strong = tokens::kLightBorderStrong,
    .text = tokens::kLightText,
    .text_muted = tokens::kLightTextMuted,
    .text_subtle = tokens::kLightTextSubtle,
    .accent = tokens::kLightAccent,
    .accent2 = tokens::kLightAccent2,
    .accent_text = tokens::kLightAccentText,
    .on_accent = tokens::kLightOnAccent,
    .focus = tokens::kLightFocus,
    .success = tokens::kLightSuccess,
    .warning = tokens::kLightWarning,
    .danger = tokens::kLightDanger,
    .sleeping = tokens::kLightSleeping,
    .hover = tokens::kLightFill2,
    .hover_opaque = tokens::kLightSurface2,
};

constexpr Palette kDark = {
    .bg = tokens::kDarkBg,
    .surface = tokens::kDarkSurface,
    .surface2 = tokens::kDarkSurface2,
    .border = tokens::kDarkBorder,
    .border_strong = tokens::kDarkBorderStrong,
    .text = tokens::kDarkText,
    .text_muted = tokens::kDarkTextMuted,
    .text_subtle = tokens::kDarkTextSubtle,
    .accent = tokens::kDarkAccent,
    .accent2 = tokens::kDarkAccent2,
    .accent_text = tokens::kDarkAccentText,
    .on_accent = tokens::kDarkOnAccent,
    .focus = tokens::kDarkFocus,
    .success = tokens::kDarkSuccess,
    .warning = tokens::kDarkWarning,
    .danger = tokens::kDarkDanger,
    .sleeping = tokens::kDarkSleeping,
    .hover = tokens::kDarkFill2,
    .hover_opaque = tokens::kDarkSurface2,
};

// Puts the profile's own accent (eg.theme.accent, carried by
// ColorProviderKey::eg_accent from ThemeService) into `p`. Why the blends:
// design.md section 1's safety rule. The fill is darkened until on-accent
// text reaches 4.5:1, accent text is moved until it reaches 4.5:1 on
// surface-2 (the lowest-contrast background of either theme), and the focus
// ring is moved until it reaches 3:1 (non-text) against the new fill, so a
// focused primary button stays visible.
// Live updates: every distinct accent makes a new ColorProviderKey, and
// ColorProviderManager caches one provider per key and never evicts. An
// accent slider or colour picker must therefore debounce and write
// eg.theme.accent only when the user settles (or on release), never on every
// drag step.
void ApplyUserAccent(SkColor accent, Palette& p) {
  const SkColor fill =
      color_utils::BlendForMinContrast(accent, p.on_accent, std::nullopt, 4.5f)
          .color;
  const SkColor text =
      color_utils::BlendForMinContrast(accent, p.surface2, std::nullopt, 4.5f)
          .color;
  p.accent = fill;
  // Why the same colour: the gradient partner belongs to the token accent; a
  // chosen accent stays one flat colour.
  p.accent2 = fill;
  p.accent_text = text;
  p.focus =
      color_utils::BlendForMinContrast(p.focus, fill, std::nullopt, 3.0f)
          .color;
}

}  // namespace

void AddEgColorMixer(ui::ColorProvider* provider,
                     const ui::ColorProviderKey& key) {
  // Why the key's colour mode: ThemeService sets it from eg.theme.mode
  // (light, dark, or "system" = match Windows; see eg_theme_mode.h), so one
  // switch drives the toolbar and, through prefers-color-scheme, every WebUI
  // page. The profile's accent (eg.theme.accent) arrives as key.eg_accent and
  // updates live: ThemeService repaints the profile's windows on a change.
  const bool dark = key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  Palette p = dark ? kDark : kLight;
  if (key.eg_accent.has_value()) {
    ApplyUserAccent(*key.eg_accent, p);
  }
  ui::ColorMixer& mixer = provider->AddMixer();
  mixer[kColorEgBg] = {p.bg};
  mixer[kColorEgSurface] = {p.surface};
  mixer[kColorEgSurface2] = {p.surface2};
  mixer[kColorEgBorder] = {p.border};
  mixer[kColorEgBorderStrong] = {p.border_strong};
  mixer[kColorEgText] = {p.text};
  mixer[kColorEgTextMuted] = {p.text_muted};
  mixer[kColorEgTextSubtle] = {p.text_subtle};
  mixer[kColorEgAccent] = {p.accent};
  mixer[kColorEgAccent2] = {p.accent2};
  mixer[kColorEgAccentText] = {p.accent_text};
  mixer[kColorEgOnAccent] = {p.on_accent};
  mixer[kColorEgFocus] = {p.focus};
  mixer[kColorEgSuccess] = {p.success};
  mixer[kColorEgWarning] = {p.warning};
  mixer[kColorEgDanger] = {p.danger};
  mixer[kColorEgSleeping] = {p.sleeping};
  mixer[kColorEgHover] = {p.hover};

  // The Xenon look for the window itself (frame, tab strip, toolbar, address
  // bar). Why only without a user colour or theme: a profile colour (P2-08
  // sets key.user_color) seeds Chromium's Material palette so each profile's
  // windows stay recognisable, and an installed theme is the user's explicit
  // choice. Why not in forced colours or high contrast: the user's
  // accessibility setting must win.
  if (key.user_color.has_value() || key.custom_theme ||
      key.forced_colors != ui::ColorProviderKey::ForcedColors::kNone ||
      key.contrast_mode == ui::ColorProviderKey::ContrastMode::kHigh) {
    return;
  }
  mixer[ui::kColorFrameActive] = {p.bg};
  mixer[ui::kColorFrameInactive] = {p.bg};
  mixer[kColorToolbar] = {p.surface};
  mixer[kColorTabBackgroundActiveFrameActive] = {p.surface};
  mixer[kColorTabBackgroundActiveFrameInactive] = {p.surface};
  // Why every inactive-tab and toolbar id, not only the base ones: mixers that
  // ran before this one resolved their derived ids already, so a base id set
  // here would not reach them.
  mixer[kColorTabBackgroundInactiveFrameActive] = {p.bg};
  mixer[kColorTabBackgroundInactiveFrameInactive] = {p.bg};
  mixer[kColorTabBackgroundInactiveHoverFrameActive] = {p.hover_opaque};
  mixer[kColorTabBackgroundInactiveHoverFrameInactive] = {p.hover_opaque};
  mixer[kColorTabForegroundActiveFrameActive] = {p.text};
  mixer[kColorTabForegroundActiveFrameInactive] = {p.text};
  mixer[kColorTabForegroundInactiveFrameActive] = {p.text_muted};
  mixer[kColorTabForegroundInactiveFrameInactive] = {p.text_muted};
  mixer[kColorTabStrokeFrameActive] = {p.border};
  mixer[kColorTabStrokeFrameInactive] = {p.border};
  mixer[kColorToolbarText] = {p.text};
  mixer[kColorToolbarButtonIcon] = {p.text_muted};
  mixer[kColorToolbarButtonIconHovered] = {p.text};
  mixer[kColorToolbarButtonIconInactive] = {p.text_subtle};
  mixer[kColorToolbarSeparator] = {p.border};
  mixer[kColorToolbarTopSeparatorFrameActive] = {p.border};
  mixer[kColorToolbarTopSeparatorFrameInactive] = {p.border};
  mixer[kColorLocationBarBackground] = {p.surface2};
  // Why a blend, not a second token: hover must sit one visible step above
  // the field in either theme; the text colour gives that direction.
  mixer[kColorLocationBarBackgroundHovered] = {
      color_utils::AlphaBlend(p.text, p.surface2, 0.06f)};
  mixer[kColorNewTabPageBackground] = {p.bg};
}

}  // namespace eg
