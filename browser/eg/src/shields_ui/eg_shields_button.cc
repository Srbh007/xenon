// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shields pill (B6-D18). See eg_shields_button.h.

#include "chrome/browser/eg/shields_ui/eg_shields_button.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/shields_ui/eg_shields_site_mode.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/page.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/label.h"
#include "url/gurl.h"

namespace eg::shields_ui {

namespace {

// Why plain strings, not a .grdp: Xenon 1.0 ships in English only (same as
// the page info row).
constexpr char16_t kBlockedPrefix[] = u"Shields: ";
constexpr char16_t kBlockedSuffix[] = u" blocked on this site";
constexpr char16_t kShieldsOff[] = u"Shields are off for this site";
constexpr char16_t kShieldsNotForPage[] = u"Shields work on web sites only";
constexpr char16_t kShieldsUnknown[] = u"Shields";

// design.md: 13 px is the small type size.
constexpr int kTextSize = 13;

}  // namespace

EgShieldsButton::EgShieldsButton(PressedCallback callback)
    : ToolbarButton(std::move(callback)) {
  const gfx::FontList base_font;
  label()->SetFontList(
      base_font.DeriveWithSizeDelta(kTextSize - base_font.GetFontSize()));
  Refresh();
}

EgShieldsButton::~EgShieldsButton() {
  if (observing_counts_) {
    RemoveBlockedCountObserver(this);
  }
}

void EgShieldsButton::SetWebContents(content::WebContents* web_contents) {
  if (web_contents == content::WebContentsObserver::web_contents()) {
    return;
  }
  Observe(web_contents);
  pref_change_registrar_.RemoveAll();
  if (web_contents) {
    if (PrefService* prefs =
            user_prefs::UserPrefs::Get(web_contents->GetBrowserContext())) {
      pref_change_registrar_.Init(prefs);
      // Why Unretained: the registrar is a member, so it never outlives
      // `this`.
      const base::RepeatingClosure refresh = base::BindRepeating(
          &EgShieldsButton::Refresh, base::Unretained(this));
      pref_change_registrar_.Add(::eg::pref_names::kShieldsEnabled, refresh);
      pref_change_registrar_.Add(::eg::pref_names::kShieldsSites, refresh);
    }
  }
  Refresh();
}

void EgShieldsButton::VisibilityChanged(views::View* starting_from,
                                        bool is_visible) {
  ToolbarButton::VisibilityChanged(starting_from, is_visible);
  UpdateObservation();
}

void EgShieldsButton::AddedToWidget() {
  ToolbarButton::AddedToWidget();
  UpdateObservation();
}

void EgShieldsButton::RemovedFromWidget() {
  ToolbarButton::RemovedFromWidget();
  UpdateObservation();
}

void EgShieldsButton::OnBlockedCountChanged(
    content::WebContents* web_contents) {
  if (web_contents &&
      web_contents == content::WebContentsObserver::web_contents()) {
    Refresh();
  }
}

void EgShieldsButton::PrimaryPageChanged(content::Page& page) {
  // A new page has a new site (maybe another mode) and a new count.
  Refresh();
}

void EgShieldsButton::WebContentsDestroyed() {
  // Why Observe(nullptr): web_contents() is still the dying tab here.
  Observe(nullptr);
  pref_change_registrar_.RemoveAll();
  Refresh();
}

void EgShieldsButton::UpdateObservation() {
  const bool wanted = GetVisible() && GetWidget();
  if (wanted == observing_counts_) {
    return;
  }
  observing_counts_ = wanted;
  if (wanted) {
    AddBlockedCountObserver(this);
    // Counts that changed while hidden were not heard.
    Refresh();
  } else {
    RemoveBlockedCountObserver(this);
  }
}

void EgShieldsButton::Refresh() {
  content::WebContents* contents =
      content::WebContentsObserver::web_contents();
  PrefService* prefs =
      contents ? user_prefs::UserPrefs::Get(contents->GetBrowserContext())
               : nullptr;
  const GURL url = contents ? contents->GetLastCommittedURL() : GURL();

  bool on = false;
  std::u16string text;
  std::u16string tooltip;
  if (!prefs) {
    tooltip = kShieldsUnknown;
  } else if (!CanSetShieldsForUrl(url)) {
    tooltip = kShieldsNotForPage;
  } else if (!IsShieldsEnabled(*prefs) ||
             GetSiteMode(*prefs, url) == ShieldsMode::kOff) {
    tooltip = kShieldsOff;
  } else {
    on = true;
    const std::optional<int> blocked = GetBlockedCount(contents);
    if (blocked.has_value() && *blocked >= 0) {
      text = base::NumberToString16(*blocked);
      tooltip = base::StrCat({kBlockedPrefix, text, kBlockedSuffix});
    } else {
      // The blocker is not running: no number rather than a wrong 0.
      tooltip = kShieldsUnknown;
    }
  }

  // Why these icons exist: Helium's helium-noise-page-info.patch adds
  // shield_check.icon and shield_cross.icon to //components/vector_icons
  // (the page info bubble uses the same pair for the Shields row).
  SetVectorIcon(on ? vector_icons::kShieldCheckIcon
                   : vector_icons::kShieldCrossIcon);
  SetText(text);
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(tooltip);
}

BEGIN_METADATA(EgShieldsButton)
END_METADATA

}  // namespace eg::shields_ui
