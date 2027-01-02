// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Xenon menu bar (B6-D18). See eg_menu_bar_bubble.h.

#include "chrome/browser/eg/toolbar/eg_menu_bar_bubble.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
#include "chrome/browser/eg/ui/eg_routes.h"
#include "chrome/browser/eg/ui/eg_theme_mode.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

namespace eg::toolbar {

namespace {

// Sizes in DIPs, from the prototype: 40 px pills (.mitem, --h-md), 8 px gaps
// (--s-2), 4 px padding inside the bar, a pill-shaped bar.
constexpr int kPillHeight = 40;
constexpr int kPillRadius = kPillHeight / 2;
constexpr int kPillSidePadding = 16;
constexpr int kIconSize = 16;
constexpr int kIconLabelGap = 8;
constexpr int kGap = 8;
constexpr int kBarPadding = 4;
constexpr int kBarRadius = (kPillHeight + 2 * kBarPadding) / 2;
constexpr int kSeparatorLength = 24;
// Why the bar is a little narrower than the toolbar (and centred under it):
// the bubble frame adds its border and shadow around the fixed width.
constexpr int kBarSideInset = 8;
constexpr int kMinBarWidth = 320;

constexpr char16_t kMenuName[] = u"Xenon menu";
constexpr char16_t kCurrentPage[] = u"Current page";

// The prototype icon name of a route (eg_routes.h) as a Chromium vector icon.
const gfx::VectorIcon& RouteIcon(std::string_view icon) {
  if (icon == "home") {
    return ::vector_icons::kHomeIcon;
  }
  if (icon == "users") {
    return ::vector_icons::kAccountCircleIcon;
  }
  if (icon == "chip") {
    return kSpeedIcon;
  }
  if (icon == "shield") {
    return ::vector_icons::kShieldIcon;
  }
  if (icon == "key") {
    return ::vector_icons::kPasswordManagerIcon;
  }
  if (icon == "puzzle") {
    return ::vector_icons::kChromeExtensionIcon;
  }
  return ::vector_icons::kSettingsIcon;
}

bool IsSamePage(const GURL& url, const GURL& page) {
  return url.is_valid() && url.SchemeIs(page.scheme()) &&
         url.host() == page.host();
}

// True when `contents` shows the page of `route`. The new tab route (B10)
// matches the Xenon new tab page (chrome://eg-newtab/) and any tab whose
// virtual URL is chrome://newtab/.
bool IsActiveRoute(const Route& route, content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  const GURL& committed = contents->GetLastCommittedURL();
  GURL virtual_url;
  if (content::NavigationEntry* entry =
          contents->GetController().GetLastCommittedEntry()) {
    virtual_url = entry->GetVirtualURL();
  }
  if (route.id == "newtab") {
    return IsSamePage(committed, GURL("chrome://eg-newtab/")) ||
           IsSamePage(virtual_url, GURL("chrome://newtab/"));
  }
  const GURL page(route.url);
  return IsSamePage(committed, page) || IsSamePage(virtual_url, page);
}

// One pill of the bar. The active page uses the accent fill.
class MenuPill : public views::MdTextButton {
  METADATA_HEADER(MenuPill, views::MdTextButton)

 public:
  MenuPill(PressedCallback callback,
           std::u16string_view label,
           const gfx::VectorIcon& icon,
           bool active);
  MenuPill(const MenuPill&) = delete;
  MenuPill& operator=(const MenuPill&) = delete;
  ~MenuPill() override;

 protected:
  // views::MdTextButton:
  void OnFocus() override;
};

MenuPill::MenuPill(PressedCallback callback,
                   std::u16string_view label,
                   const gfx::VectorIcon& icon,
                   bool active)
    : views::MdTextButton(std::move(callback), label) {
  const ui::ColorId foreground = active ? kColorEgOnAccent : kColorEgText;
  const ui::ColorId background = active ? kColorEgAccent : kColorEgSurface;
  SetCornerRadius(kPillRadius);
  SetMinSize(gfx::Size(0, kPillHeight));
  SetCustomPadding(gfx::Insets::VH(0, kPillSidePadding));
  SetImageLabelSpacing(kIconLabelGap);
  SetImageModel(views::Button::STATE_NORMAL,
                ui::ImageModel::FromVectorIcon(icon, ui::ColorVariant(foreground),
                                               kIconSize));
  SetEnabledTextColors(ui::ColorVariant(foreground));
  SetBgColorOverride(ui::ColorVariant(background));
  // Why the stroke matches the fill: the prototype pills have no border.
  SetStrokeColorOverride(ui::ColorVariant(background));
  if (active) {
    GetViewAccessibility().SetDescription(std::u16string(kCurrentPage));
  }
}

MenuPill::~MenuPill() = default;

void MenuPill::OnFocus() {
  views::MdTextButton::OnFocus();
  // Why: Left and Right move focus along a row that can be wider than the
  // bar; the focused pill must scroll into view.
  ScrollViewToVisible();
}

BEGIN_METADATA(MenuPill)
END_METADATA

// The theme pill: "Light theme" while the window is dark, "Dark theme" while
// it is light (prototype). It reads the colour the user sees, so it is right
// for "Match Windows" too, and it relabels itself when the theme changes.
class ThemePill : public MenuPill {
  METADATA_HEADER(ThemePill, MenuPill)

 public:
  ThemePill();
  ThemePill(const ThemePill&) = delete;
  ThemePill& operator=(const ThemePill&) = delete;
  ~ThemePill() override;

  // views::MdTextButton:
  void OnThemeChanged() override;

 private:
  bool IsDark() const;
  void Toggle();
};

ThemePill::ThemePill()
    : MenuPill(base::BindRepeating(&ThemePill::Toggle, base::Unretained(this)),
               u"Dark theme",
               ::vector_icons::kLightbulbIcon,
               /*active=*/false) {}

ThemePill::~ThemePill() = default;

void ThemePill::OnThemeChanged() {
  MenuPill::OnThemeChanged();
  SetText(IsDark() ? u"Light theme" : u"Dark theme");
}

bool ThemePill::IsDark() const {
  const ui::ColorProvider* const provider = GetColorProvider();
  return provider && color_utils::IsDark(provider->GetColor(kColorEgBg));
}

void ThemePill::Toggle() {
  // Writes Local State eg.theme.mode; ThemeService applies it to every
  // profile (eg_theme_mode.h), and OnThemeChanged() relabels this pill.
  SaveThemeMode(IsDark() ? ThemeMode::kLight : ThemeMode::kDark);
}

BEGIN_METADATA(ThemePill)
END_METADATA

// The bar's contents: a horizontally scrollable row of pills.
class MenuBarView : public views::View {
  METADATA_HEADER(MenuBarView, views::View)

 public:
  MenuBarView(BrowserWindowInterface* browser, base::RepeatingClosure close);
  MenuBarView(const MenuBarView&) = delete;
  MenuBarView& operator=(const MenuBarView&) = delete;
  ~MenuBarView() override;

  // The pill that takes focus when the bar opens: the current page, else the
  // first pill.
  views::View* initial_focus() { return initial_focus_; }

 private:
  void OpenRoute(const std::string& url);
  void FreeMemory();

  raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingClosure close_;
  raw_ptr<views::View> initial_focus_ = nullptr;
};

MenuBarView::MenuBarView(BrowserWindowInterface* browser,
                         base::RepeatingClosure close)
    : browser_(browser), close_(std::move(close)) {
  SetLayoutManager(std::make_unique<views::FillLayout>());
  GetViewAccessibility().SetRole(ax::mojom::Role::kNavigation);
  GetViewAccessibility().SetName(std::u16string(kMenuName));

  auto* scroll = AddChildView(std::make_unique<views::ScrollView>());
  scroll->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kHiddenButEnabled);
  scroll->SetVerticalScrollBarMode(views::ScrollView::ScrollBarMode::kDisabled);
  scroll->SetBackgroundColor(std::nullopt);
  scroll->SetDrawOverflowIndicator(false);
  scroll->ClipHeightTo(kPillHeight, kPillHeight);

  auto* row = scroll->SetContents(std::make_unique<views::View>());
  auto* layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), kGap));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  content::WebContents* active_contents = nullptr;
  if (::tabs::TabInterface* tab =
          browser_ ? browser_->GetActiveTabInterface() : nullptr) {
    active_contents = tab->GetContents();
  }

  views::View* first = nullptr;
  for (const Route& route : GetRoutes()) {
    if (!route.in_menu) {
      continue;
    }
    const bool active = IsActiveRoute(route, active_contents);
    auto* pill = row->AddChildView(std::make_unique<MenuPill>(
        base::BindRepeating(&MenuBarView::OpenRoute, base::Unretained(this),
                            std::string(route.url)),
        // Labels are ASCII (eg_routes.cc).
        base::ASCIIToUTF16(route.label),
        RouteIcon(route.icon), active));
    if (!first) {
      first = pill;
    }
    if (active && !initial_focus_) {
      initial_focus_ = pill;
    }
  }

  auto* separator = row->AddChildView(std::make_unique<views::Separator>());
  separator->SetOrientation(views::Separator::Orientation::kVertical);
  separator->SetPreferredLength(kSeparatorLength);
  separator->SetColorId(kColorEgBorder);

  auto* free_memory = row->AddChildView(std::make_unique<MenuPill>(
      base::BindRepeating(&MenuBarView::FreeMemory, base::Unretained(this)),
      u"Free memory", kBoltIcon, /*active=*/false));
  row->AddChildView(std::make_unique<ThemePill>());

  if (!first) {
    first = free_memory;
  }
  if (!initial_focus_) {
    initial_focus_ = first;
  }
}

MenuBarView::~MenuBarView() = default;

void MenuBarView::OpenRoute(const std::string& url) {
  if (browser_) {
    ShowSingletonTab(browser_, GURL(url));
  }
  close_.Run();
}

void MenuBarView::FreeMemory() {
  memory::EgMemoryPolicy* const policy = memory::EgMemoryPolicy::Get();
  const int slept = policy ? policy->FreeMemoryNow() : 0;
  // Real numbers only: the count of tabs put to sleep now (the memory page
  // shows the megabytes once fresh process numbers arrive).
  std::u16string message;
  if (!policy) {
    message = u"Memory tools are not ready yet.";
  } else if (slept == 0) {
    message = u"Already lean. Idle tabs are asleep.";
  } else if (slept == 1) {
    message = u"1 idle tab is asleep. It wakes when you click it.";
  } else {
    message = base::NumberToString16(slept) +
              u" idle tabs are asleep. They wake when you click them.";
  }
  // Why the anchor (the toolbar): this view's widget hides right after, and
  // a screen reader may drop a message from a hidden window.
  views::View* speaker = this;
  if (views::Widget* widget = GetWidget()) {
    if (views::BubbleDialogDelegate* bubble =
            widget->widget_delegate()->AsBubbleDialogDelegate()) {
      if (views::View* anchor = bubble->GetAnchorView()) {
        speaker = anchor;
      }
    }
  }
  speaker->GetViewAccessibility().AnnouncePolitely(message);
  close_.Run();
}

BEGIN_METADATA(MenuBarView)
END_METADATA

// Owns the bubble's delegate and widget (CLIENT_OWNS_WIDGET) and lives as
// long as the bar is open. At most one exists (g_bubble).
class MenuBarBubble;
MenuBarBubble* g_bubble = nullptr;

class MenuBarBubble : public views::WidgetObserver {
 public:
  MenuBarBubble(views::View* anchor,
                BrowserWindowInterface* browser,
                base::OnceClosure on_closed);
  MenuBarBubble(const MenuBarBubble&) = delete;
  MenuBarBubble& operator=(const MenuBarBubble&) = delete;
  ~MenuBarBubble() override;

  // Closes the bar (pill pressed, CloseMenuBarBubble()).
  void Close();

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  // Esc, a click outside and Close() all end here (MakeCloseSynchronous).
  void OnCloseRequested(views::Widget::ClosedReason reason);
  // Forgets the bar, tells the owner and deletes `this` in a posted task.
  // Why posted: this runs inside widget and delegate calls that still touch
  // them on return.
  void Finish(bool hide);

  bool finished_ = false;
  base::OnceClosure on_closed_;
  // Why this order: widget_ is destroyed before delegate_ (reverse order),
  // as the widget holds a raw pointer to its delegate.
  std::unique_ptr<views::BubbleDialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<MenuBarBubble> weak_factory_{this};
};

MenuBarBubble::MenuBarBubble(views::View* anchor,
                             BrowserWindowInterface* browser,
                             base::OnceClosure on_closed)
    : on_closed_(std::move(on_closed)) {
  delegate_ = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::TOP_CENTER);
  delegate_->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate_->SetShowTitle(false);
  delegate_->SetShowCloseButton(false);
  delegate_->SetAccessibleTitle(std::u16string(kMenuName));
  delegate_->set_margins(gfx::Insets(kBarPadding));
  delegate_->set_corner_radius(kBarRadius);
  // Solid surface colour: no backdrop blur in native views (B6-D14).
  delegate_->SetBackgroundColor(ui::ColorVariant(kColorEgSurface));
  delegate_->SetEnableArrowKeyTraversal(true);
  delegate_->set_adjust_if_offscreen(true);
  delegate_->set_fixed_width(
      std::max(anchor->width() - 2 * kBarSideInset, kMinBarWidth));

  auto* contents = delegate_->SetContentsView(std::make_unique<MenuBarView>(
      browser,
      base::BindRepeating(&MenuBarBubble::Close, weak_factory_.GetWeakPtr())));
  delegate_->SetInitiallyFocusedView(contents->initial_focus());

  widget_ = views::BubbleDialogDelegate::CreateBubble(
      delegate_.get(), base::BindOnce(&MenuBarBubble::OnCloseRequested,
                                      weak_factory_.GetWeakPtr()));
  widget_observation_.Observe(widget_.get());
  widget_->Show();
}

MenuBarBubble::~MenuBarBubble() {
  if (g_bubble == this) {
    g_bubble = nullptr;
  }
  widget_observation_.Reset();
  widget_.reset();
}

void MenuBarBubble::Close() {
  if (finished_ || !widget_) {
    return;
  }
  widget_->CloseWithReason(views::Widget::ClosedReason::kUnspecified);
}

void MenuBarBubble::OnWidgetDestroying(views::Widget* widget) {
  // Why: the native window can go without Close() (the browser window closed
  // under the bar).
  Finish(/*hide=*/false);
}

void MenuBarBubble::OnCloseRequested(views::Widget::ClosedReason reason) {
  Finish(/*hide=*/true);
}

void MenuBarBubble::Finish(bool hide) {
  if (finished_) {
    return;
  }
  finished_ = true;
  if (g_bubble == this) {
    g_bubble = nullptr;
  }
  widget_observation_.Reset();
  if (hide && widget_) {
    widget_->Hide();
  }
  if (on_closed_) {
    std::move(on_closed_).Run();
  }
  base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE, this);
}

}  // namespace

void ShowMenuBarBubble(views::View* anchor,
                       BrowserWindowInterface* browser,
                       base::OnceClosure on_closed) {
  CloseMenuBarBubble();
  if (!anchor || !anchor->GetWidget() || !browser) {
    if (on_closed) {
      std::move(on_closed).Run();
    }
    return;
  }
  g_bubble = new MenuBarBubble(anchor, browser, std::move(on_closed));
}

bool CloseMenuBarBubble() {
  if (!g_bubble) {
    return false;
  }
  g_bubble->Close();
  return true;
}

bool IsMenuBarBubbleShowing() {
  return g_bubble != nullptr;
}

}  // namespace eg::toolbar
