// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon menu button (B6-D18). See eg_xenon_menu_button.h.

#include "chrome/browser/eg/toolbar/eg_xenon_menu_button.h"

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/eg/toolbar/eg_menu_bar_bubble.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/view.h"

namespace eg::toolbar {

namespace {

// See closed_at_. Longer than a click, shorter than a deliberate second one.
constexpr base::TimeDelta kReopenGuard = base::Milliseconds(250);

}  // namespace

EgXenonMenuButton::EgXenonMenuButton(BrowserWindowInterface* browser)
    : ToolbarButton(base::BindRepeating(&EgXenonMenuButton::OnPressed,
                                        base::Unretained(this))),
      browser_(browser) {
  SetVectorIcon(kGridViewIcon);
  SetTooltipText(u"Xenon menu");
  GetViewAccessibility().SetName(u"Xenon menu");
  GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kDialog);
  GetViewAccessibility().SetIsCollapsed();
}

EgXenonMenuButton::~EgXenonMenuButton() {
  // Why: an open bar anchored on the toolbar must not outlive it. The weak
  // pointers go first, so closing does not call back into this half-destroyed
  // button.
  weak_factory_.InvalidateWeakPtrs();
  highlight_.reset();
  if (expanded_) {
    CloseMenuBarBubble();
  }
}

void EgXenonMenuButton::SetExpanded(bool expanded) {
  if (expanded_ == expanded) {
    return;
  }
  expanded_ = expanded;
  if (expanded) {
    highlight_.emplace(AddAnchorHighlight());
    GetViewAccessibility().SetIsExpanded();
  } else {
    highlight_.reset();
    GetViewAccessibility().SetIsCollapsed();
  }
}

bool EgXenonMenuButton::IsExpanded() const {
  return expanded_;
}

void EgXenonMenuButton::OnPressed() {
  if (expanded_ && CloseMenuBarBubble()) {
    return;
  }
  if (!closed_at_.is_null() &&
      base::TimeTicks::Now() - closed_at_ < kReopenGuard) {
    return;
  }
  // Why the parent: the bar hangs under the whole toolbar, not this button.
  views::View* const anchor = parent() ? parent() : this;
  SetExpanded(true);
  ShowMenuBarBubble(anchor, browser_,
                    base::BindOnce(&EgXenonMenuButton::OnMenuBarClosed,
                                   weak_factory_.GetWeakPtr()));
}

void EgXenonMenuButton::OnMenuBarClosed() {
  closed_at_ = base::TimeTicks::Now();
  SetExpanded(false);
}

BEGIN_METADATA(EgXenonMenuButton)
END_METADATA

}  // namespace eg::toolbar
