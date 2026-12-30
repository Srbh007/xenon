// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon colour tokens for native (toolbar) code.
// Purpose: the same light, dark and profile colours the EG pages use, as SkColor constants.
// GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.
// Derived colours (accent hover) are left out.

#ifndef CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_
#define CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_

#include "third_party/skia/include/core/SkColor.h"

namespace eg::tokens {

inline constexpr SkColor kLightBg = SkColorSetRGB(0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightSurface = SkColorSetRGB(0xF6, 0xF7, 0xF9);
inline constexpr SkColor kLightSurface2 = SkColorSetRGB(0xEC, 0xEE, 0xF2);
inline constexpr SkColor kLightBorder = SkColorSetRGB(0xD9, 0xDD, 0xE3);
inline constexpr SkColor kLightText = SkColorSetRGB(0x14, 0x17, 0x1C);
inline constexpr SkColor kLightTextMuted = SkColorSetRGB(0x5B, 0x64, 0x70);
inline constexpr SkColor kLightAccent = SkColorSetRGB(0x0E, 0x7C, 0x66);
inline constexpr SkColor kLightOnAccent = SkColorSetRGB(0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightFocus = SkColorSetRGB(0x1A, 0x73, 0xE8);
inline constexpr SkColor kLightSuccess = SkColorSetRGB(0x1E, 0x7B, 0x34);
inline constexpr SkColor kLightWarning = SkColorSetRGB(0x9A, 0x5B, 0x00);
inline constexpr SkColor kLightDanger = SkColorSetRGB(0xB3, 0x26, 0x1E);
inline constexpr SkColor kLightSleeping = SkColorSetRGB(0x6B, 0x72, 0x80);

inline constexpr SkColor kDarkBg = SkColorSetRGB(0x12, 0x14, 0x17);
inline constexpr SkColor kDarkSurface = SkColorSetRGB(0x1B, 0x1E, 0x23);
inline constexpr SkColor kDarkSurface2 = SkColorSetRGB(0x25, 0x2A, 0x31);
inline constexpr SkColor kDarkBorder = SkColorSetRGB(0x34, 0x3A, 0x43);
inline constexpr SkColor kDarkText = SkColorSetRGB(0xEC, 0xEE, 0xF1);
inline constexpr SkColor kDarkTextMuted = SkColorSetRGB(0xA3, 0xAB, 0xB6);
inline constexpr SkColor kDarkAccent = SkColorSetRGB(0x3F, 0xBF, 0x9F);
inline constexpr SkColor kDarkOnAccent = SkColorSetRGB(0x0B, 0x15, 0x12);
inline constexpr SkColor kDarkFocus = SkColorSetRGB(0x8A, 0xB4, 0xF8);
inline constexpr SkColor kDarkSuccess = SkColorSetRGB(0x6C, 0xCB, 0x83);
inline constexpr SkColor kDarkWarning = SkColorSetRGB(0xF0, 0xB2, 0x5A);
inline constexpr SkColor kDarkDanger = SkColorSetRGB(0xF2, 0x85, 0x7D);
inline constexpr SkColor kDarkSleeping = SkColorSetRGB(0x8B, 0x92, 0x9C);

inline constexpr SkColor kProfilePalette[10] = {
    SkColorSetRGB(0x0E, 0x7C, 0x66),
    SkColorSetRGB(0x1A, 0x73, 0xE8),
    SkColorSetRGB(0xC2, 0x41, 0x0C),
    SkColorSetRGB(0x93, 0x33, 0xEA),
    SkColorSetRGB(0xB9, 0x1C, 0x1C),
    SkColorSetRGB(0x03, 0x69, 0xA1),
    SkColorSetRGB(0xA1, 0x62, 0x07),
    SkColorSetRGB(0x15, 0x80, 0x3D),
    SkColorSetRGB(0xBE, 0x18, 0x5D),
    SkColorSetRGB(0x4B, 0x55, 0x63),
};

}  // namespace eg::tokens

#endif  // CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_
