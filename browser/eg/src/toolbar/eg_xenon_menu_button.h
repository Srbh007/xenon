// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon menu button (B6-D18): the 2x2 grid button next to Extensions. It
// opens and closes the Xenon menu bar (eg_menu_bar_bubble.h) under the
// toolbar, and tells screen readers whether the bar is open (aria-expanded).

#ifndef CHROME_BROWSER_EG_TOOLBAR_EG_XENON_MENU_BUTTON_H_
#define CHROME_BROWSER_EG_TOOLBAR_EG_XENON_MENU_BUTTON_H_

#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

class BrowserWindowInterface;

namespace eg::toolbar {

class EgXenonMenuButton : public ToolbarButton {
  METADATA_HEADER(EgXenonMenuButton, ToolbarButton)

 public:
  explicit EgXenonMenuButton(BrowserWindowInterface* browser);
  EgXenonMenuButton(const EgXenonMenuButton&) = delete;
  EgXenonMenuButton& operator=(const EgXenonMenuButton&) = delete;
  ~EgXenonMenuButton() override;

  // Marks the button expanded (the bar is open: pressed look, aria-expanded
  // true) or collapsed.
  void SetExpanded(bool expanded);
  bool IsExpanded() const;

 private:
  void OnPressed();
  void OnMenuBarClosed();

  raw_ptr<BrowserWindowInterface> browser_;
  bool expanded_ = false;
  std::optional<views::Button::ScopedAnchorHighlight> highlight_;
  // When the bar last closed. Why: a click on this button while the bar is
  // open first closes the bar (it loses focus on mouse down); the click that
  // follows must not open it again.
  base::TimeTicks closed_at_;
  base::WeakPtrFactory<EgXenonMenuButton> weak_factory_{this};
};

}  // namespace eg::toolbar

#endif  // CHROME_BROWSER_EG_TOOLBAR_EG_XENON_MENU_BUTTON_H_
