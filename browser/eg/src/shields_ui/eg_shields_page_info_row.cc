// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/eg/shields_ui/eg_shields_page_info_row.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/eg/shields_ui/eg_shields_blocked_count.h"
#include "chrome/browser/eg/shields_ui/eg_shields_site_mode.h"
#include "chrome/browser/eg/webui/eg_webui_hosts.h"
#include "chrome/browser/ui/views/controls/rich_controls_container_view.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/common/url_constants.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/simple_combobox_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/range/range.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/styled_label.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace eg::shields_ui {

namespace {

// Why plain strings, not a .grdp: Xenon 1.0 ships in English only, and a
// shared strings file would be edited by several lanes at once. A later
// i18n card moves these to IDS_ ids.
constexpr char16_t kTitle[] = u"Shields";
constexpr char16_t kComboboxName[] = u"Shields for this site";
constexpr char16_t kModeStandard[] = u"Standard";
constexpr char16_t kModeStrict[] = u"Strict";
constexpr char16_t kModeOff[] = u"Off";
constexpr char16_t kStatusStandard[] = u"Blocking ads and trackers";
constexpr char16_t kStatusStrict[] = u"Strict blocking; some pages may break";
constexpr char16_t kStatusOff[] = u"Off for this site";
constexpr char16_t kStatusDisabled[] = u"Turned off for all sites in Settings";
constexpr char16_t kBlockedOne[] = u"1 blocked on this page";
constexpr char16_t kBlockedMany[] = u" blocked on this page";
constexpr char16_t kSettingsLink[] = u"Shields settings for every site";

// Combobox rows, in this order.
// Why std::array: a C array indexed by a variable trips -Wunsafe-buffer-usage.
constexpr std::array<ShieldsMode, 3> kModes = {
    ShieldsMode::kStandard, ShieldsMode::kStrict, ShieldsMode::kOff};

size_t ModeToIndex(ShieldsMode mode) {
  for (size_t i = 0; i < kModes.size(); ++i) {
    if (kModes[i] == mode) {
      return i;
    }
  }
  return 0;
}

// The second line of the row: the blocked count when the blocker knows it,
// otherwise what the mode does.
std::u16string StatusText(ShieldsMode mode, std::optional<int> blocked) {
  if (mode == ShieldsMode::kOff) {
    return kStatusOff;
  }
  if (blocked.has_value() && *blocked >= 0) {
    if (*blocked == 1) {
      return kBlockedOne;
    }
    return base::StrCat({base::NumberToString16(*blocked), kBlockedMany});
  }
  return mode == ShieldsMode::kStrict ? kStatusStrict : kStatusStandard;
}

class EgShieldsPageInfoRow : public views::View, public BlockedCountObserver {
  METADATA_HEADER(EgShieldsPageInfoRow, views::View)

 public:
  EgShieldsPageInfoRow(content::WebContents* web_contents,
                       const GURL& site_url,
                       const ui::ImageModel& on_icon,
                       const ui::ImageModel& off_icon)
      : web_contents_(web_contents->GetWeakPtr()),
        site_url_(site_url),
        on_icon_(on_icon),
        off_icon_(off_icon) {
    SetUseDefaultFillLayout(true);
    row_ = AddChildView(std::make_unique<RichControlsContainerView>());
    row_->SetTitle(kTitle);

    PrefService* prefs = Prefs();
    const bool enabled = prefs && IsShieldsEnabled(*prefs);
    enabled_ = enabled;
    const ShieldsMode mode =
        prefs ? GetSiteMode(*prefs, site_url_) : ShieldsMode::kStandard;
    status_label_ = row_->AddSecondaryLabel(std::u16string());

    std::vector<ui::SimpleComboboxModel::Item> items;
    items.emplace_back(kModeStandard);
    items.emplace_back(kModeStrict);
    items.emplace_back(kModeOff);
    auto combobox = std::make_unique<views::Combobox>(
        std::make_unique<ui::SimpleComboboxModel>(std::move(items)));
    combobox->SetSelectedIndex(ModeToIndex(mode));
    combobox->SetTooltipTextAndAccessibleName(kComboboxName);
    combobox->SetEnabled(enabled);
    combobox->SetProperty(
        views::kMarginsKey,
        gfx::Insets::VH(0, views::LayoutProvider::Get()->GetDistanceMetric(
                               views::DISTANCE_RELATED_LABEL_HORIZONTAL)));
    // Why Unretained: the combobox is a child, so it never outlives `this`.
    combobox->SetCallback(base::BindRepeating(
        &EgShieldsPageInfoRow::OnModeSelected, base::Unretained(this)));
    combobox_ = row_->AddControl(std::move(combobox));

    if (enabled) {
      UpdateForMode(mode);
    } else {
      row_->SetIcon(off_icon_);
      status_label_->SetText(kStatusDisabled);
    }

    // Why inside the row: its FlexRule measures the secondary labels, so the
    // link wraps with the status instead of widening the bubble.
    views::StyledLabel* settings_link =
        row_->AddSecondaryStyledLabel(kSettingsLink);
    // Why Unretained: the link is a child, so it never outlives `this`.
    settings_link->AddStyleRange(
        gfx::Range(0, std::u16string_view(kSettingsLink).size()),
        views::StyledLabel::RangeStyleInfo::CreateForLink(base::BindRepeating(
            &EgShieldsPageInfoRow::OpenShieldsSettings,
            base::Unretained(this))));

    // Refreshes the count while the bubble is open (R6).
    AddBlockedCountObserver(this);

    // Why: same flex rule as the permission rows, so a long status wraps
    // instead of widening the bubble.
    SetProperty(views::kFlexBehaviorKey,
                views::FlexSpecification(
                    base::BindRepeating(&RichControlsContainerView::FlexRule,
                                        base::Unretained(row_))));
  }
  EgShieldsPageInfoRow(const EgShieldsPageInfoRow&) = delete;
  EgShieldsPageInfoRow& operator=(const EgShieldsPageInfoRow&) = delete;
  ~EgShieldsPageInfoRow() override { RemoveBlockedCountObserver(this); }

  // BlockedCountObserver:
  void OnBlockedCountChanged(content::WebContents* web_contents) override {
    PrefService* prefs = Prefs();
    if (!enabled_ || !prefs || web_contents != web_contents_.get()) {
      return;
    }
    status_label_->SetText(StatusText(GetSiteMode(*prefs, site_url_),
                                      GetBlockedCount(web_contents)));
  }

 private:
  // Profile prefs of the tab, or null once the tab is gone.
  PrefService* Prefs() const {
    return web_contents_
               ? user_prefs::UserPrefs::Get(web_contents_->GetBrowserContext())
               : nullptr;
  }

  void UpdateForMode(ShieldsMode mode) {
    row_->SetIcon(mode == ShieldsMode::kOff ? off_icon_ : on_icon_);
    status_label_->SetText(StatusText(
        mode, web_contents_ ? GetBlockedCount(web_contents_.get())
                            : std::nullopt));
  }

  // Saves the picked mode and reloads, because requests already made on
  // this page were filtered with the old mode.
  void OnModeSelected() {
    const std::optional<size_t> index = combobox_->GetSelectedIndex();
    PrefService* prefs = Prefs();
    if (!index.has_value() || *index >= kModes.size() || !prefs) {
      return;
    }
    const ShieldsMode mode = kModes[*index];
    if (mode == GetSiteMode(*prefs, site_url_)) {
      return;
    }
    SetSiteMode(*prefs, site_url_, mode);
    UpdateForMode(mode);
    web_contents_->GetController().Reload(content::ReloadType::NORMAL,
                                          /*check_for_repost=*/true);
  }

  // Opens chrome://eg-shields in a new tab next to this one.
  void OpenShieldsSettings() {
    if (!web_contents_) {
      return;
    }
    web_contents_->OpenURL(
        content::OpenURLParams(
            GURL(base::StrCat({content::kChromeUIScheme,
                               url::kStandardSchemeSeparator,
                               ::eg::webui::kShieldsHost})),
            content::Referrer(), WindowOpenDisposition::kNewForegroundTab,
            ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
            /*is_renderer_initiated=*/false),
        /*navigation_handle_callback=*/{});
  }

  base::WeakPtr<content::WebContents> web_contents_;
  // eg.shields.enabled when the row was made; a change closes nothing, so
  // the row keeps showing "off for all sites" until it is reopened.
  bool enabled_ = false;
  const GURL site_url_;
  const ui::ImageModel on_icon_;
  const ui::ImageModel off_icon_;
  raw_ptr<RichControlsContainerView> row_ = nullptr;
  raw_ptr<views::Label> status_label_ = nullptr;
  raw_ptr<views::Combobox> combobox_ = nullptr;
};

BEGIN_METADATA(EgShieldsPageInfoRow)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateShieldsPageInfoRow(
    content::WebContents* web_contents,
    const GURL& site_url,
    const ui::ImageModel& on_icon,
    const ui::ImageModel& off_icon) {
  if (!web_contents || !CanSetShieldsForUrl(site_url)) {
    return nullptr;
  }
  return std::make_unique<EgShieldsPageInfoRow>(web_contents, site_url,
                                                on_icon, off_icon);
}

}  // namespace eg::shields_ui
