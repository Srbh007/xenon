// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_EG_UI_EG_COLOR_MIXER_H_
#define CHROME_BROWSER_EG_UI_EG_COLOR_MIXER_H_

namespace ui {
class ColorProvider;
struct ColorProviderKey;
}  // namespace ui

namespace eg {

// Sets the kColorEg* ids (chrome_color_id.h) from the Xenon design tokens
// (design/tokens.json via eg_color_tokens.h), light or dark by the key's
// color mode. Called from AddChromeColorMixers().
void AddEgColorMixer(ui::ColorProvider* provider,
                     const ui::ColorProviderKey& key);

}  // namespace eg

#endif  // CHROME_BROWSER_EG_UI_EG_COLOR_MIXER_H_
