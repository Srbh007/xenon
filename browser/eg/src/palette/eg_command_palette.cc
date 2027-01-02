// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The command palette dialog (build 6, D17). See eg_command_palette.h.
// Built like the quick profile switcher (switcher/eg_quick_switcher.cc): one
// owner object per dialog, CLIENT_OWNS_WIDGET, focus kept in the field.

#include "chrome/browser/eg/palette/eg_command_palette.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/memory/eg_memory_policy.h"
#include "chrome/browser/eg/palette/eg_palette_commands.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profiles/eg_profile_color.h"
#include "chrome/browser/eg/search/eg_search_default.h"
#include "chrome/browser/eg/shields_ui/eg_shields_site_mode.h"
#include "chrome/browser/eg/switcher/eg_quick_switcher.h"
#include "chrome/browser/eg/ui/eg_routes.h"
#include "chrome/browser/eg/ui/eg_theme_mode.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_collection.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/search_engine_type.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/base_window.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom-shared.h"
#include "ui/color/color_id.h"
#include "ui/color/color_variant.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/gfx/text_constants.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/dialog_delegate.h"
#include "url/gurl.h"

namespace eg::palette {

namespace {

// Why English literals: Xenon ships English only for now (as the quick
// switcher and the branding strings do); these move to a .grd when the
// browser is translated. Texts are the approved prototype's.
constexpr char16_t kTitle[] = u"Commands";
constexpr char16_t kSearchPlaceholder[] =
    u"Type a command, a tab or a profile";
constexpr char16_t kListName[] = u"Commands";
constexpr char16_t kNoMatch[] =
    u"Nothing matches. Try memory, profile or shields.";

// Action ids (PaletteItem::id).
constexpr char kActionFreeMemory[] = "action:free-memory";
constexpr char kActionSwitchProfile[] = "action:switch-profile";
constexpr char kActionShields[] = "action:shields";
constexpr char kActionNewProfile[] = "action:new-profile";
constexpr char kActionSearchEngine[] = "action:search-engine";
constexpr char kActionDarkTheme[] = "action:theme-dark";
constexpr char kActionLightTheme[] = "action:theme-light";
constexpr char kActionSettings[] = "action:settings";

constexpr char kProfilesUrl[] = "chrome://eg-profiles";
constexpr char kSettingsUrl[] = "chrome://settings";
// The route the Settings action already covers (no second "Open Settings").
constexpr std::string_view kSettingsRouteId = "settings";

// Sizes in DIPs, on the 8 px grid. Why 48 px rows: two lines (16 px title,
// 13 px hint) and a 44 px click target. Why 8 rows: the list never scrolls,
// and typing two letters puts the wanted row on top.
constexpr int kDialogWidth = 560;
constexpr int kRowHeight = 48;
constexpr int kIconSize = 16;
constexpr int kRowRadius = 8;
constexpr int kChipRadius = 4;
constexpr int kSpacing = 8;
constexpr int kTitleSize = 16;
constexpr int kHintSize = 13;

ui::ColorVariant Token(int id) {
  return ui::ColorVariant(static_cast<ui::ColorId>(id));
}

// `size` px from the platform UI font, so the palette keeps the system face.
gfx::FontList FontOfSize(int size) {
  const gfx::FontList base;
  return base.DeriveWithSizeDelta(size - base.GetFontSize());
}

// One row and what running it needs. Only one of the target fields is used,
// per kind.
struct Entry {
  Entry() = default;
  Entry(const Entry&) = delete;
  Entry& operator=(const Entry&) = delete;
  Entry(Entry&&) = default;
  Entry& operator=(Entry&&) = default;
  ~Entry() = default;

  PaletteItem item;
  raw_ptr<const gfx::VectorIcon> icon = nullptr;
  std::optional<SkColor> dot_color;  // Profiles: the EgProfileMeta colour.
  ui::ImageModel favicon;            // Tabs: the page's icon, if it has one.
  GURL url;                          // Pages and the URL actions.
  base::FilePath profile_path;       // Profiles.
  base::WeakPtr<BrowserWindowInterface> window;  // Tabs.
  base::WeakPtr<content::WebContents> tab;       // Tabs.
};

Entry MakeEntry(PaletteItem::Kind kind,
                std::u16string title,
                std::u16string hint,
                std::string id,
                const gfx::VectorIcon* icon) {
  Entry entry;
  entry.item = PaletteItem(kind, std::move(title), std::move(hint), u"",
                           std::move(id));
  entry.icon = icon;
  return entry;
}

// The engine the palette offers instead of the current default: Bing when
// Google is the default, Google otherwise (Google is Xenon's default, D8).
bool DefaultEngineIsGoogle(Profile* profile) {
  TemplateURLService* const service =
      TemplateURLServiceFactory::GetForProfile(profile);
  const TemplateURL* const engine =
      service ? service->GetDefaultSearchProvider() : nullptr;
  return engine && engine->GetEngineType(service->search_terms_data()) ==
                       SEARCH_ENGINE_GOOGLE;
}

// The rows, in the prototype's order inside each kind. Read once per
// opening: the dialog lives a few seconds, so no observers are needed.
std::vector<Entry> ReadEntries(BrowserWindowInterface* browser) {
  std::vector<Entry> entries;
  Profile* const profile = browser->GetProfile();

  // Actions.
  {
    Entry entry = MakeEntry(PaletteItem::Kind::kAction, u"Free memory now",
                            u"Put idle tabs to sleep", kActionFreeMemory,
                            &vector_icons::kDatabaseIcon);
    entries.push_back(std::move(entry));
  }
  {
    // Why Ctrl+Shift+M and not the prototype's keys: that is the quick
    // switcher (DM2), which this row opens; Ctrl+Shift+P is Chromium's system
    // print dialog (D17).
    Entry entry = MakeEntry(PaletteItem::Kind::kAction, u"Switch profile",
                            u"Open the quick profile switcher",
                            kActionSwitchProfile,
                            &vector_icons::kAccountCircleIcon);
    entry.item.shortcut = u"Ctrl+Shift+M";
    entries.push_back(std::move(entry));
  }
  content::WebContents* const active =
      browser->GetTabStripModel()->GetActiveWebContents();
  const PrefService* const prefs = profile->GetPrefs();
  if (active && prefs && shields_ui::IsShieldsEnabled(*prefs) &&
      shields_ui::CanSetShieldsForUrl(active->GetLastCommittedURL())) {
    const GURL& site = active->GetLastCommittedURL();
    const bool off = shields_ui::GetSiteMode(*prefs, site) ==
                     shields_ui::ShieldsMode::kOff;
    Entry entry = MakeEntry(
        PaletteItem::Kind::kAction,
        off ? u"Turn Shields on for this site"
            : u"Turn Shields off for this site",
        base::UTF8ToUTF16(site.host()), kActionShields,
        &vector_icons::kShieldIcon);
    entries.push_back(std::move(entry));
  }
  {
    Entry entry = MakeEntry(PaletteItem::Kind::kAction, u"New profile",
                            u"Up to 50, each with its own Gmail",
                            kActionNewProfile, &vector_icons::kAccountCircleIcon);
    entry.url = GURL(kProfilesUrl);
    entries.push_back(std::move(entry));
  }
  {
    const bool google = DefaultEngineIsGoogle(profile);
    Entry entry = MakeEntry(PaletteItem::Kind::kAction,
                            google ? u"Search with Bing instead"
                                   : u"Search with Google instead",
                            u"Changes the default engine", kActionSearchEngine,
                            &vector_icons::kSearchIcon);
    entries.push_back(std::move(entry));
  }
  {
    // Why both rows for "Match Windows": which scheme Windows shows is not
    // known here without the native theme, so the user picks either.
    PrefService* const local_state = g_browser_process->local_state();
    const ThemeMode mode =
        local_state ? ParseThemeMode(local_state->GetString(
                          pref_names::kThemeMode))
                    : ThemeMode::kSystem;
    if (mode != ThemeMode::kDark) {
      entries.push_back(MakeEntry(PaletteItem::Kind::kAction,
                                  u"Switch to dark theme",
                                  u"Or match Windows in Settings",
                                  kActionDarkTheme, &vector_icons::kLightbulbIcon));
    }
    if (mode != ThemeMode::kLight) {
      entries.push_back(MakeEntry(PaletteItem::Kind::kAction,
                                  u"Switch to light theme",
                                  u"Or match Windows in Settings",
                                  kActionLightTheme,
                                  &vector_icons::kLightbulbIcon));
    }
  }
  {
    Entry entry = MakeEntry(PaletteItem::Kind::kAction, u"Settings",
                            u"Start-up, privacy, look and feel",
                            kActionSettings, &vector_icons::kSettingsIcon);
    entry.url = GURL(kSettingsUrl);
    entries.push_back(std::move(entry));
  }

  // Pages: the Xenon menu's routes (architecture 5.1).
  for (const Route& route : GetRoutes()) {
    if (!route.in_menu || route.id == kSettingsRouteId) {
      continue;
    }
    Entry entry = MakeEntry(
        PaletteItem::Kind::kPage,
        u"Open " + base::UTF8ToUTF16(route.label),
        u"xenon://" + base::UTF8ToUTF16(route.id),
        "page:" + std::string(route.id), &vector_icons::kHomeIcon);
    entry.url = GURL(route.url);
    entries.push_back(std::move(entry));
  }

  // Profiles: every other profile, as the profile picker lists them; "Open"
  // when it has a window.
  std::vector<base::FilePath> open_paths;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&open_paths](BrowserWindowInterface* window) {
        open_paths.push_back(window->GetProfile()->GetPath());
        return true;
      });
  ProfileManager* const profile_manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (profile_manager) {
    PrefService* const local_state = g_browser_process->local_state();
    const base::DictValue empty;
    const base::DictValue& metas =
        local_state ? local_state->GetDict(pref_names::kProfiles) : empty;
    // Why not the original profile's path for incognito: an incognito path is
    // the original's, and Go to that profile still opens its normal window.
    const base::FilePath current = profile->GetPath();
    size_t index = 0;
    for (ProfileAttributesEntry* attributes :
         profile_manager->GetProfileAttributesStorage()
             .GetAllProfilesAttributesSortedForDisplay()) {
      // Why skip omitted profiles: Chromium hides them everywhere.
      if (!attributes || attributes->IsOmitted() ||
          attributes->GetPath() == current) {
        continue;
      }
      const bool open = std::ranges::contains(open_paths, attributes->GetPath());
      Entry entry = MakeEntry(PaletteItem::Kind::kProfile,
                              u"Go to " + attributes->GetName(),
                              open ? u"Open" : u"Closed",
                              "profile:" + base::NumberToString(index++),
                              nullptr);
      entry.dot_color =
          GetProfileColorFromMeta(metas, attributes->GetEgProfileId());
      entry.profile_path = attributes->GetPath();
      entries.push_back(std::move(entry));
    }
  }

  // Tabs of every window. Why incognito windows only when the palette opens
  // in one of that profile: their titles must not show in a normal window.
  size_t tab_index = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* window) {
        if (window->GetProfile()->IsOffTheRecord() &&
            window->GetProfile() != profile) {
          return true;
        }
        TabStripModel* const tabs = window->GetTabStripModel();
        for (int i = 0; i < tabs->count(); ++i) {
          content::WebContents* const contents = tabs->GetWebContentsAt(i);
          if (!contents) {
            continue;
          }
          const GURL& url = contents->GetLastCommittedURL();
          std::u16string title = contents->GetTitle();
          if (title.empty()) {
            title = base::UTF8ToUTF16(url.spec());
          }
          std::u16string hint = base::UTF8ToUTF16(url.host());
          if (hint.empty()) {
            hint = base::UTF8ToUTF16(url.spec());
          }
          Entry entry = MakeEntry(PaletteItem::Kind::kTab, std::move(title),
                                  std::move(hint),
                                  "tab:" + base::NumberToString(tab_index++),
                                  nullptr);
          if (auto* driver =
                  favicon::ContentFaviconDriver::FromWebContents(contents)) {
            const gfx::Image icon = driver->GetFavicon();
            if (!icon.IsEmpty()) {
              entry.favicon = ui::ImageModel::FromImage(icon);
            }
          }
          entry.window = window->GetWeakPtr();
          entry.tab = contents->GetWeakPtr();
          entries.push_back(std::move(entry));
        }
        return true;
      },
      BrowserCollection::Order::kActivation);
  return entries;
}

// The mark at the start of a row: the favicon, a vector icon, or a round
// colour dot (profiles, and tabs without a favicon).
std::unique_ptr<views::View> MakeIcon(const Entry& entry) {
  if (!entry.favicon.IsEmpty() || entry.icon) {
    auto image = std::make_unique<views::ImageView>(
        entry.icon ? ui::ImageModel::FromVectorIcon(
                         *entry.icon, Token(kColorEgTextMuted), kIconSize)
                   : entry.favicon);
    image->SetImageSize(gfx::Size(kIconSize, kIconSize));
    image->SetPreferredSize(gfx::Size(kIconSize, kIconSize));
    return image;
  }
  auto dot = std::make_unique<views::View>();
  dot->SetPreferredSize(gfx::Size(kIconSize, kIconSize));
  const ui::ColorVariant fill = entry.dot_color
                                    ? ui::ColorVariant(*entry.dot_color)
                                    : Token(kColorEgTextMuted);
  dot->SetBackground(
      views::CreateRoundedRectBackground(fill, kIconSize / 2.0f));
  return dot;
}

// One list row: icon, title over hint, shortcut chip. Rows are never focused
// (focus stays in the search field); the field points screen readers at the
// selected row through its active descendant.
class RowView : public views::BoxLayoutView {
  METADATA_HEADER(RowView, views::BoxLayoutView)

 public:
  RowView(const Entry& entry,
          base::RepeatingClosure on_click,
          int pos_in_set,
          int set_size)
      : on_click_(std::move(on_click)) {
    const PaletteItem& item = entry.item;
    SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    SetBetweenChildSpacing(kSpacing * 2);
    SetInsideBorderInsets(gfx::Insets::VH(0, kSpacing * 2));
    // Why width 0: the list (BoxLayout, cross axis stretch) gives every row
    // the dialog's content width.
    SetPreferredSize(gfx::Size(0, kRowHeight));

    AddChildView(MakeIcon(entry));

    auto* text = AddChildView(std::make_unique<views::BoxLayoutView>());
    text->SetOrientation(views::BoxLayout::Orientation::kVertical);
    text->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStart);
    SetFlexForView(text, 1);
    views::Label* title = text->AddChildView(std::make_unique<views::Label>(
        item.title, views::style::CONTEXT_DIALOG_BODY_TEXT,
        views::style::STYLE_PRIMARY));
    title->SetFontList(FontOfSize(kTitleSize));
    title->SetEnabledColor(Token(kColorEgText));
    title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title->SetElideBehavior(gfx::ELIDE_TAIL);
    if (!item.hint.empty()) {
      views::Label* hint = text->AddChildView(std::make_unique<views::Label>(
          item.hint, views::style::CONTEXT_DIALOG_BODY_TEXT,
          views::style::STYLE_SECONDARY));
      hint->SetFontList(FontOfSize(kHintSize));
      hint->SetEnabledColor(Token(kColorEgTextMuted));
      hint->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      hint->SetElideBehavior(gfx::ELIDE_TAIL);
    }

    if (!item.shortcut.empty()) {
      views::Label* chip = AddChildView(std::make_unique<views::Label>(
          item.shortcut, views::style::CONTEXT_DIALOG_BODY_TEXT,
          views::style::STYLE_SECONDARY));
      chip->SetFontList(FontOfSize(kHintSize));
      chip->SetEnabledColor(Token(kColorEgTextMuted));
      chip->SetBorder(
          views::CreateEmptyBorder(gfx::Insets::VH(kSpacing / 2, kSpacing)));
      chip->SetBackground(views::CreateRoundedRectBackground(
          Token(kColorEgSurface2), kChipRadius));
    }

    std::u16string accessible_name = item.title;
    if (!item.hint.empty()) {
      accessible_name += u", " + item.hint;
    }
    if (!item.shortcut.empty()) {
      accessible_name += u", " + item.shortcut;
    }
    GetViewAccessibility().SetRole(ax::mojom::Role::kListBoxOption);
    GetViewAccessibility().SetName(accessible_name);
    GetViewAccessibility().SetPosInSet(pos_in_set);
    GetViewAccessibility().SetSetSize(set_size);
    SetSelected(false);
  }
  RowView(const RowView&) = delete;
  RowView& operator=(const RowView&) = delete;
  ~RowView() override = default;

  // Why a token background, not a focus ring: the keyboard focus stays in
  // the search field, so the selection needs its own visible mark.
  void SetSelected(bool selected) {
    SetBackground(selected ? views::CreateRoundedRectBackground(
                                 Token(kColorEgSurface2), kRowRadius)
                           : nullptr);
    GetViewAccessibility().SetIsSelected(selected);
  }

  // views::View:
  bool OnMousePressed(const ui::MouseEvent& event) override {
    return event.IsOnlyLeftMouseButton();
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (event.IsOnlyLeftMouseButton() && HitTestPoint(event.location())) {
      on_click_.Run();
    }
  }

 private:
  base::RepeatingClosure on_click_;
};

BEGIN_METADATA(RowView)
END_METADATA

// Owns the dialog delegate and its widget (CLIENT_OWNS_WIDGET) and lives as
// long as the dialog. At most one exists (g_palette).
class CommandPalette;
CommandPalette* g_palette = nullptr;

class CommandPalette : public views::TextfieldController,
                       public views::WidgetObserver {
 public:
  explicit CommandPalette(BrowserWindowInterface* browser)
      : browser_(browser->GetWeakPtr()), entries_(ReadEntries(browser)) {
    items_.reserve(entries_.size());
    for (const Entry& entry : entries_) {
      items_.push_back(entry.item);
    }

    delegate_ = std::make_unique<views::DialogDelegate>();
    delegate_->SetModalType(ui::mojom::ModalType::kWindow);
    delegate_->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    // Why a title that is not shown: screen readers name the dialog with it;
    // on screen the search field says what the palette is.
    delegate_->SetTitle(std::u16string(kTitle));
    delegate_->SetShowTitle(false);
    delegate_->SetShowCloseButton(false);
    delegate_->set_fixed_width(kDialogWidth + 2 * kSpacing);
    delegate_->SetOwnershipOfNewWidget(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET);

    auto contents = std::make_unique<views::BoxLayoutView>();
    contents->SetOrientation(views::BoxLayout::Orientation::kVertical);
    contents->SetBetweenChildSpacing(kSpacing);
    contents->SetInsideBorderInsets(gfx::Insets::VH(kSpacing, kSpacing));

    search_ = contents->AddChildView(std::make_unique<views::Textfield>());
    search_->set_controller(this);
    search_->SetPlaceholderText(kSearchPlaceholder);
    search_->SetFontList(FontOfSize(kTitleSize));
    search_->GetViewAccessibility().SetName(std::u16string(kSearchPlaceholder));

    rows_ = contents->AddChildView(std::make_unique<views::BoxLayoutView>());
    rows_->SetOrientation(views::BoxLayout::Orientation::kVertical);
    // Why a fixed height: the dialog never resizes or jumps while typing.
    rows_->SetPreferredSize(
        gfx::Size(0, kRowHeight * static_cast<int>(kMaxPaletteRows)));
    rows_->GetViewAccessibility().SetRole(ax::mojom::Role::kListBox);
    rows_->GetViewAccessibility().SetName(std::u16string(kListName));
    // The field drives the list: a combobox text field that controls it.
    search_->GetViewAccessibility().SetRole(
        ax::mojom::Role::kTextFieldWithComboBox);
    const int32_t list_id = rows_->GetViewAccessibility().GetUniqueId();
    search_->GetViewAccessibility().SetControlIds({list_id});

    delegate_->SetInitiallyFocusedView(search_.get());
    delegate_->SetContentsView(std::move(contents));
    Rebuild();

    widget_ = base::WrapUnique(constrained_window::CreateBrowserModalDialogViews(
        delegate_.get(), browser->GetWindow()->GetNativeWindow()));
    // Why: Esc and the parent going away both call Close(); this makes them
    // end in one place, CloseAndDelete().
    widget_->MakeCloseSynchronous(base::BindOnce(
        &CommandPalette::OnCloseRequested, weak_factory_.GetWeakPtr()));
    widget_observation_.Observe(widget_.get());
    widget_->Show();
  }
  CommandPalette(const CommandPalette&) = delete;
  CommandPalette& operator=(const CommandPalette&) = delete;

  ~CommandPalette() override {
    if (g_palette == this) {
      g_palette = nullptr;
    }
    widget_observation_.Reset();
    // Why the widget first: it holds a raw pointer to delegate_.
    widget_.reset();
  }

  // Ends the dialog now. Why the delete is posted: this can run inside a
  // DialogDelegate or widget call that still touches delegate_ on return.
  void CloseAndDelete() {
    if (closing_) {
      return;
    }
    closing_ = true;
    if (g_palette == this) {
      g_palette = nullptr;
    }
    ForgetViews();
    widget_observation_.Reset();
    widget_.reset();
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                               this);
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    Rebuild();
  }
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override {
    if (key_event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    switch (key_event.key_code()) {
      case ui::VKEY_DOWN:
        Select(selected_ + 1);
        return true;
      case ui::VKEY_UP:
        Select(selected_ == 0 ? 0 : selected_ - 1);
        return true;
      case ui::VKEY_RETURN:
        RunRow(selected_);
        return true;
      case ui::VKEY_ESCAPE:
        // Why here too: the dialog's own Esc accelerator normally wins, but
        // an IME or a future Textfield change must not leave Esc dead.
        PostClose();
        return true;
      default:
        return false;
    }
  }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override {
    // Why: the native window can go without Close() (the browser window
    // closed under the dialog); the controller must not outlive it. Why no
    // widget_.reset() here: the widget is still running this notification,
    // so the destructor (posted) frees it.
    if (closing_) {
      return;
    }
    closing_ = true;
    if (g_palette == this) {
      g_palette = nullptr;
    }
    ForgetViews();
    widget_observation_.Reset();
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                               this);
  }

 private:
  void OnCloseRequested(views::Widget::ClosedReason reason) {
    CloseAndDelete();
  }

  // Why: the views belong to the widget; once it goes they must not be used.
  void ForgetViews() {
    row_views_.clear();
    empty_ = nullptr;
    search_ = nullptr;
    rows_ = nullptr;
  }

  void PostClose() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CommandPalette::CloseAndDelete,
                                  weak_factory_.GetWeakPtr()));
  }

  // Refills the list for the current search text and selects the first row.
  void Rebuild() {
    if (!rows_ || !search_) {
      return;
    }
    shown_ = FilterPaletteItems(items_, search_->GetText());
    // Why drop rows without an entry: row_views_[i] must run shown_[i]
    // (ids are unique, so this removes nothing today).
    std::erase_if(shown_, [this](const PaletteItem& item) {
      return FindEntry(item.id) == nullptr;
    });
    // Why clear the pointers first: they must not dangle while the rows go.
    row_views_.clear();
    empty_ = nullptr;
    rows_->RemoveAllChildViews();
    const int set_size = static_cast<int>(shown_.size());
    for (size_t i = 0; i < shown_.size(); ++i) {
      row_views_.push_back(rows_->AddChildView(std::make_unique<RowView>(
          *FindEntry(shown_[i].id),
          base::BindRepeating(&CommandPalette::RunRowSoon,
                              weak_factory_.GetWeakPtr(), i),
          static_cast<int>(i) + 1, set_size)));
    }
    // Why a status role: a screen reader hears it while the focus stays in
    // the search field.
    if (row_views_.empty()) {
      empty_ = rows_->AddChildView(std::make_unique<views::Label>(
          kNoMatch, views::style::CONTEXT_DIALOG_BODY_TEXT,
          views::style::STYLE_SECONDARY));
      empty_->SetFontList(FontOfSize(kTitleSize));
      empty_->SetEnabledColor(Token(kColorEgTextMuted));
      empty_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      empty_->SetBorder(
          views::CreateEmptyBorder(gfx::Insets::VH(kSpacing, kSpacing * 2)));
      empty_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
      // Once per change into the empty state, and not while building.
      if (!was_empty_ && widget_) {
        search_->GetViewAccessibility().AnnouncePolitely(kNoMatch);
      }
    }
    was_empty_ = row_views_.empty();
    selected_ = 0;
    Select(0);
  }

  // Moves the selection to `index` (clamped to the list).
  void Select(size_t index) {
    if (row_views_.empty()) {
      search_->GetViewAccessibility().ClearActiveDescendant();
      return;
    }
    if (index >= row_views_.size()) {
      index = row_views_.size() - 1;
    }
    row_views_[selected_]->SetSelected(false);
    selected_ = index;
    RowView* row = row_views_[selected_];
    row->SetSelected(true);
    search_->GetViewAccessibility().SetActiveDescendant(*row);
  }

  const Entry* FindEntry(const std::string& id) const {
    for (const Entry& entry : entries_) {
      if (entry.item.id == id) {
        return &entry;
      }
    }
    return nullptr;
  }

  void RunRow(size_t row) {
    if (row >= row_views_.size()) {
      return;  // Nothing matches: Enter does nothing, the dialog stays.
    }
    RunRowSoon(row);
  }

  // Why posted: a click or Enter arrives inside the row's or the field's own
  // event handler, and closing destroys those views.
  void RunRowSoon(size_t row) {
    selected_ = row;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CommandPalette::RunAndClose,
                                  weak_factory_.GetWeakPtr(), row));
  }

  // Closes the dialog first, so focus goes back to the window before the
  // command moves it (another window, a new tab, the quick switcher).
  void RunAndClose(size_t row) {
    if (closing_ || row >= shown_.size()) {
      return;
    }
    const std::string id = shown_[row].id;
    const base::WeakPtr<BrowserWindowInterface> browser = browser_;
    // Copied out: `this` is deleted soon after CloseAndDelete().
    const Entry* found = FindEntry(id);
    if (!found) {
      CloseAndDelete();
      return;
    }
    const PaletteItem::Kind kind = found->item.kind;
    const GURL url = found->url;
    const base::FilePath profile_path = found->profile_path;
    const base::WeakPtr<BrowserWindowInterface> window = found->window;
    const base::WeakPtr<content::WebContents> tab = found->tab;
    CloseAndDelete();
    Run(browser.get(), kind, id, url, profile_path, window, tab);
  }

  static void Run(BrowserWindowInterface* browser,
                  PaletteItem::Kind kind,
                  const std::string& id,
                  const GURL& url,
                  const base::FilePath& profile_path,
                  const base::WeakPtr<BrowserWindowInterface>& window,
                  const base::WeakPtr<content::WebContents>& tab) {
    switch (kind) {
      case PaletteItem::Kind::kPage:
        if (browser && url.is_valid()) {
          ShowSingletonTab(browser, url);
        }
        return;
      case PaletteItem::Kind::kProfile:
        // Why always_create false: a profile with a window already open gets
        // that window focused instead of a second one.
        ::profiles::SwitchToProfile(profile_path, /*always_create=*/false);
        return;
      case PaletteItem::Kind::kTab:
        ActivateTab(window.get(), tab.get());
        return;
      case PaletteItem::Kind::kAction:
        RunAction(browser, id, url);
        return;
    }
  }

  // Makes `tab` the active tab of `window` and brings the window forward.
  // Does nothing when either closed while the palette was open.
  static void ActivateTab(BrowserWindowInterface* window,
                          content::WebContents* tab) {
    if (!window || !tab || window->IsDeleteScheduled()) {
      return;
    }
    TabStripModel* const tabs = window->GetTabStripModel();
    const int index = tabs->GetIndexOfWebContents(tab);
    if (index < 0) {
      return;
    }
    tabs->ActivateTabAt(index);
    window->GetWindow()->Activate();
  }

  static void RunAction(BrowserWindowInterface* browser,
                        const std::string& id,
                        const GURL& url) {
    if (id == kActionFreeMemory) {
      if (memory::EgMemoryPolicy* policy = memory::EgMemoryPolicy::Get()) {
        policy->FreeMemoryNow();
      }
      return;
    }
    if (id == kActionDarkTheme || id == kActionLightTheme) {
      SaveThemeMode(id == kActionDarkTheme ? ThemeMode::kDark
                                           : ThemeMode::kLight);
      return;
    }
    if (!browser || browser->IsDeleteScheduled()) {
      return;
    }
    Profile* const profile = browser->GetProfile();
    if (id == kActionSwitchProfile) {
      // The same as Ctrl+Shift+M (IDC_EG_QUICK_PROFILE_SWITCHER).
      switcher::ShowQuickProfileSwitcher(
          browser->GetWindow()->GetNativeWindow(), profile);
    } else if (id == kActionShields) {
      ToggleShields(browser);
    } else if (id == kActionSearchEngine) {
      eg::search::SetDefaultEngine(
          profile, DefaultEngineIsGoogle(profile) ? "bing" : "google");
    } else if (id == kActionNewProfile || id == kActionSettings) {
      ShowSingletonTab(browser, url);
    }
  }

  // Shields off for the active tab's site, or back on (standard) when it is
  // off; then the tab reloads, as the address bar Shields row does. Why
  // standard and not the old mode: "on" is what the row says; strict is set
  // in the Shields row.
  static void ToggleShields(BrowserWindowInterface* browser) {
    content::WebContents* const active =
        browser->GetTabStripModel()->GetActiveWebContents();
    PrefService* const prefs = browser->GetProfile()->GetPrefs();
    if (!active || !prefs) {
      return;
    }
    const GURL site = active->GetLastCommittedURL();
    if (!shields_ui::CanSetShieldsForUrl(site)) {
      return;
    }
    const bool off = shields_ui::GetSiteMode(*prefs, site) ==
                     shields_ui::ShieldsMode::kOff;
    shields_ui::SetSiteMode(*prefs, site,
                            off ? shields_ui::ShieldsMode::kStandard
                                : shields_ui::ShieldsMode::kOff);
    active->GetController().Reload(content::ReloadType::NORMAL,
                                   /*check_for_repost=*/true);
  }

  const base::WeakPtr<BrowserWindowInterface> browser_;
  const std::vector<Entry> entries_;
  std::vector<PaletteItem> items_;
  std::vector<PaletteItem> shown_;
  std::vector<raw_ptr<RowView>> row_views_;
  size_t selected_ = 0;
  bool closing_ = false;
  bool was_empty_ = false;

  raw_ptr<views::Textfield> search_ = nullptr;
  raw_ptr<views::BoxLayoutView> rows_ = nullptr;
  raw_ptr<views::Label> empty_ = nullptr;

  // Why this order: widget_ is destroyed before delegate_ (reverse order).
  std::unique_ptr<views::DialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<CommandPalette> weak_factory_{this};
};

}  // namespace

void ShowCommandPalette(BrowserWindowInterface* browser) {
  if (!browser || !browser->GetWindow() ||
      !browser->GetWindow()->GetNativeWindow()) {
    return;
  }
  if (g_palette) {
    g_palette->CloseAndDelete();
  }
  g_palette = new CommandPalette(browser);
}

}  // namespace eg::palette
