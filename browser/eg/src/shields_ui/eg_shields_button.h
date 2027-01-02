// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon Shields pill (B6-D18, R8): a toolbar button right of the address
// bar with a shield icon and the number of requests Shields blocked on the
// page the active tab shows. The toolbar (L20) owns its placement, gives it
// the pressed callback (open page info on the Shields row) and calls
// SetWebContents() on every active tab change. The count updates live
// through BlockedCountObserver; the icon follows the site's Shields mode
// (eg.shields.sites, eg.shields.enabled).

#ifndef CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BUTTON_H_
#define CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BUTTON_H_

#include "chrome/browser/eg/shields_ui/eg_shields_blocked_count.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/metadata/metadata_header_macros.h"

namespace content {
class Page;
class WebContents;
}  // namespace content

namespace eg::shields_ui {

class EgShieldsButton : public ToolbarButton,
                        public BlockedCountObserver,
                        public content::WebContentsObserver {
  METADATA_HEADER(EgShieldsButton, ToolbarButton)

 public:
  explicit EgShieldsButton(PressedCallback callback);
  EgShieldsButton(const EgShieldsButton&) = delete;
  EgShieldsButton& operator=(const EgShieldsButton&) = delete;
  ~EgShieldsButton() override;

  // The tab whose count is shown; null shows no count.
  void SetWebContents(content::WebContents* web_contents);

  // views::View:
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;
  void AddedToWidget() override;
  void RemovedFromWidget() override;

  // BlockedCountObserver:
  void OnBlockedCountChanged(content::WebContents* web_contents) override;

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override;
  void WebContentsDestroyed() override;

 private:
  // Listens to counts only while this button is visible in a window, so a
  // hidden pill (eg.toolbar.buttons without shields) costs nothing.
  void UpdateObservation();
  // Re-reads the count and the site's mode and updates icon, text, tooltip
  // and accessible name.
  void Refresh();

  bool observing_counts_ = false;
  PrefChangeRegistrar pref_change_registrar_;
};

}  // namespace eg::shields_ui

#endif  // CHROME_BROWSER_EG_SHIELDS_UI_EG_SHIELDS_BUTTON_H_
