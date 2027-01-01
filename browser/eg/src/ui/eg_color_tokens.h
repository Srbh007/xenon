// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon colour tokens for native (toolbar) code.
// Purpose: the same light, dark and profile colours the EG pages use, as SkColor constants.
// GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.
// Derived colours (accent hover) are left out; rgba() tokens keep their alpha.

#ifndef CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_
#define CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_

#include "third_party/skia/include/core/SkColor.h"

namespace eg::tokens {

inline constexpr SkColor kLightBg = SkColorSetRGB(0xF4, 0xF2, 0xFA);
inline constexpr SkColor kLightSurface = SkColorSetRGB(0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightSurface2 = SkColorSetRGB(0xE5, 0xE2, 0xEE);
inline constexpr SkColor kLightBorder = SkColorSetRGB(0xD6, 0xD3, 0xE1);
inline constexpr SkColor kLightBorderStrong = SkColorSetRGB(0x88, 0x82, 0xA1);
inline constexpr SkColor kLightText = SkColorSetRGB(0x17, 0x13, 0x2B);
inline constexpr SkColor kLightTextMuted = SkColorSetRGB(0x42, 0x3B, 0x5E);
inline constexpr SkColor kLightTextSubtle = SkColorSetRGB(0x5F, 0x58, 0x80);
inline constexpr SkColor kLightAccent = SkColorSetRGB(0x7C, 0x3A, 0xED);
inline constexpr SkColor kLightAccent2 = SkColorSetRGB(0xA2, 0x1C, 0xAF);
inline constexpr SkColor kLightAccentText = SkColorSetRGB(0x6D, 0x28, 0xD9);
inline constexpr SkColor kLightOnAccent = SkColorSetRGB(0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightFocus = SkColorSetRGB(0x7C, 0x3A, 0xED);
inline constexpr SkColor kLightSuccess = SkColorSetRGB(0x0D, 0x6B, 0x63);
inline constexpr SkColor kLightWarning = SkColorSetRGB(0x9A, 0x4A, 0x07);
inline constexpr SkColor kLightDanger = SkColorSetRGB(0xBE, 0x12, 0x3C);
inline constexpr SkColor kLightSleeping = SkColorSetRGB(0x5F, 0x58, 0x80);
inline constexpr SkColor kLightFill1 = SkColorSetARGB(0x0D, 0x1C, 0x12, 0x48);
inline constexpr SkColor kLightFill2 = SkColorSetARGB(0x12, 0x1C, 0x12, 0x48);
inline constexpr SkColor kLightFill3 = SkColorSetARGB(0x17, 0x1C, 0x12, 0x48);
inline constexpr SkColor kLightFill4 = SkColorSetARGB(0x1F, 0x1C, 0x12, 0x48);
inline constexpr SkColor kLightWell = SkColorSetARGB(0x0D, 0x1C, 0x12, 0x48);
inline constexpr SkColor kLightGlass1 = SkColorSetARGB(0x9E, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightGlass2 = SkColorSetARGB(0xEB, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightGlass3 = SkColorSetARGB(0xF0, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kLightScrim = SkColorSetARGB(0x52, 0x17, 0x13, 0x2B);
inline constexpr SkColor kLightHighlight = SkColorSetARGB(0xF2, 0xFF, 0xFF, 0xFF);

inline constexpr SkColor kDarkBg = SkColorSetRGB(0x0B, 0x09, 0x16);
inline constexpr SkColor kDarkSurface = SkColorSetRGB(0x1B, 0x16, 0x33);
inline constexpr SkColor kDarkSurface2 = SkColorSetRGB(0x2D, 0x29, 0x43);
inline constexpr SkColor kDarkBorder = SkColorSetRGB(0x2B, 0x29, 0x34);
inline constexpr SkColor kDarkBorderStrong = SkColorSetRGB(0x68, 0x66, 0x6F);
inline constexpr SkColor kDarkText = SkColorSetRGB(0xF5, 0xF3, 0xFF);
inline constexpr SkColor kDarkTextMuted = SkColorSetRGB(0xCF, 0xC9, 0xEA);
inline constexpr SkColor kDarkTextSubtle = SkColorSetRGB(0xA8, 0xA1, 0xC8);
inline constexpr SkColor kDarkAccent = SkColorSetRGB(0x7C, 0x3A, 0xED);
inline constexpr SkColor kDarkAccent2 = SkColorSetRGB(0xA2, 0x1C, 0xAF);
inline constexpr SkColor kDarkAccentText = SkColorSetRGB(0xC4, 0xB5, 0xFD);
inline constexpr SkColor kDarkOnAccent = SkColorSetRGB(0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkFocus = SkColorSetRGB(0xC4, 0xB5, 0xFD);
inline constexpr SkColor kDarkSuccess = SkColorSetRGB(0x5E, 0xEA, 0xD4);
inline constexpr SkColor kDarkWarning = SkColorSetRGB(0xFB, 0xBF, 0x24);
inline constexpr SkColor kDarkDanger = SkColorSetRGB(0xFB, 0x71, 0x85);
inline constexpr SkColor kDarkSleeping = SkColorSetRGB(0xA8, 0xA1, 0xC8);
inline constexpr SkColor kDarkFill1 = SkColorSetARGB(0x0F, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkFill2 = SkColorSetARGB(0x14, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkFill3 = SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkFill4 = SkColorSetARGB(0x26, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkWell = SkColorSetARGB(0x47, 0x00, 0x00, 0x00);
inline constexpr SkColor kDarkGlass1 = SkColorSetARGB(0x94, 0x14, 0x10, 0x26);
inline constexpr SkColor kDarkGlass2 = SkColorSetARGB(0x13, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kDarkGlass3 = SkColorSetARGB(0xDB, 0x1E, 0x18, 0x38);
inline constexpr SkColor kDarkScrim = SkColorSetARGB(0x8C, 0x05, 0x03, 0x0C);
inline constexpr SkColor kDarkHighlight = SkColorSetARGB(0x14, 0xFF, 0xFF, 0xFF);

inline constexpr SkColor kProfilePalette[10] = {
    SkColorSetRGB(0x7C, 0x3A, 0xED),
    SkColorSetRGB(0x25, 0x63, 0xEB),
    SkColorSetRGB(0xC2, 0x41, 0x0C),
    SkColorSetRGB(0xBE, 0x18, 0x5D),
    SkColorSetRGB(0xB9, 0x1C, 0x1C),
    SkColorSetRGB(0x03, 0x69, 0xA1),
    SkColorSetRGB(0xA1, 0x62, 0x07),
    SkColorSetRGB(0x15, 0x80, 0x3D),
    SkColorSetRGB(0x0F, 0x76, 0x6E),
    SkColorSetRGB(0x4B, 0x55, 0x63),
};

}  // namespace eg::tokens

#endif  // CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_
