// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The quick profile switcher dialog (P2-17). See eg_quick_switcher.h.

#include "chrome/browser/eg/switcher/eg_quick_switcher.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/eg/prefs/eg_prefs.h"
#include "chrome/browser/eg/profiles/eg_profile_color.h"
#include "chrome/browser/eg/switcher/eg_switcher_match.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom-shared.h"
#include "ui/color/color_id.h"
#include "ui/color/color_variant.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/dialog_delegate.h"

namespace eg::switcher {

namespace {

// Why English literals: Xenon ships English only for now (as the branding
// strings do); these move to a .grd when the browser is translated.
constexpr char16_t kTitle[] = u"Switch profile";
constexpr char16_t kSearchPlaceholder[] = u"Search profiles";
constexpr char16_t kListName[] = u"Profiles";
constexpr char16_t kThisWindow[] = u"This window";
constexpr char16_t kNoMatch[] = u"No profile matches";
constexpr char16_t kNoProfiles[] = u"No profiles yet";

// Sizes in DIPs. kDialogWidth is the content width the dialog is fixed to;
// rows take the list's width from it (the scroll view stretches them), never
// a width of their own. Why 8 rows: with 50 profiles the list scrolls, but two typed
// letters put the wanted profile on top (DM2), so more rows add nothing.
constexpr int kDialogWidth = 360;
constexpr int kRowHeight = 36;
constexpr int kVisibleRows = 8;
constexpr size_t kPageRows = 8;  // Page Up and Page Down move this far.
constexpr int kDotSize = 12;
constexpr int kRowRadius = 6;
constexpr int kSpacing = 8;

// One profile as the dialog shows it.
struct SwitcherProfile {
  base::FilePath path;
  std::u16string name;
  std::u16string group;
  std::optional<SkColor> color;
  bool is_current = false;
};

// Reads every profile the profile picker shows, in its order, with the
// EgProfileMeta colour and group from Local State eg.profiles (architecture
// 4.1). Why once per opening: the dialog lives a few seconds, and the list is
// small, so no observer is needed.
std::vector<SwitcherProfile> ReadProfiles(const base::FilePath& current_path) {
  std::vector<SwitcherProfile> profiles;
  ProfileManager* const profile_manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!profile_manager) {
    return profiles;
  }
  PrefService* const local_state = g_browser_process->local_state();
  const base::DictValue empty;
  const base::DictValue& metas =
      local_state ? local_state->GetDict(pref_names::kProfiles) : empty;

  for (ProfileAttributesEntry* entry :
       profile_manager->GetProfileAttributesStorage()
           .GetAllProfilesAttributesSortedForDisplay()) {
    // Why skip omitted profiles: Chromium hides them everywhere (they are
    // half-made or being deleted); opening one would bring it back.
    if (!entry || entry->IsOmitted()) {
      continue;
    }
    SwitcherProfile profile;
    profile.path = entry->GetPath();
    profile.name = entry->GetName();
    const std::string eg_id = entry->GetEgProfileId();
    profile.color = GetProfileColorFromMeta(metas, eg_id);
    if (const base::DictValue* meta = metas.FindDict(eg_id)) {
      if (const std::string* group = meta->FindString("group")) {
        profile.group = base::UTF8ToUTF16(*group);
      }
    }
    profile.is_current = profile.path == current_path;
    profiles.push_back(std::move(profile));
  }
  return profiles;
}

// The round colour mark at the start of a row. Without a colour it uses the
// muted text token, so every row keeps the same shape.
std::unique_ptr<views::View> MakeDot(std::optional<SkColor> color) {
  auto dot = std::make_unique<views::View>();
  dot->SetPreferredSize(gfx::Size(kDotSize, kDotSize));
  const ui::ColorVariant fill =
      color ? ui::ColorVariant(*color)
            : ui::ColorVariant(static_cast<ui::ColorId>(kColorEgTextMuted));
  dot->SetBackground(views::CreateRoundedRectBackground(fill, kDotSize / 2.0f));
  return dot;
}

// One list row: colour dot, name, then the group or "This window". Rows are
// never focused (focus stays in the search field); the field points screen
// readers at the selected row through its active descendant.
class RowView : public views::BoxLayoutView {
  METADATA_HEADER(RowView, views::BoxLayoutView)

 public:
  RowView(const SwitcherProfile& profile,
          base::RepeatingClosure on_click,
          int pos_in_set,
          int set_size)
      : on_click_(std::move(on_click)) {
    SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    SetBetweenChildSpacing(kSpacing);
    SetInsideBorderInsets(gfx::Insets::VH(0, kSpacing));
    // Why width 0: the list (BoxLayout, cross axis stretch) gives every row
    // the scroll view's width, which comes from the dialog's content width.
    SetPreferredSize(gfx::Size(0, kRowHeight));

    AddChildView(MakeDot(profile.color));
    views::Label* name = AddChildView(std::make_unique<views::Label>(
        profile.name, views::style::CONTEXT_DIALOG_BODY_TEXT,
        views::style::STYLE_PRIMARY));
    name->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name->SetElideBehavior(gfx::ELIDE_TAIL);
    SetFlexForView(name, 1);

    std::u16string detail = profile.is_current ? kThisWindow : profile.group;
    if (!detail.empty()) {
      views::Label* detail_label = AddChildView(std::make_unique<views::Label>(
          detail, views::style::CONTEXT_DIALOG_BODY_TEXT,
          views::style::STYLE_SECONDARY));
      detail_label->SetElideBehavior(gfx::ELIDE_TAIL);
    }

    std::u16string accessible_name = profile.name;
    if (!detail.empty()) {
      accessible_name += u", " + detail;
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
    SetBackground(selected
                      ? views::CreateRoundedRectBackground(
                            ui::ColorVariant(
                                static_cast<ui::ColorId>(kColorEgSurface2)),
                            kRowRadius)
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
// long as the dialog. At most one exists (g_switcher).
class QuickSwitcher;
QuickSwitcher* g_switcher = nullptr;

class QuickSwitcher : public views::TextfieldController,
                      public views::WidgetObserver {
 public:
  QuickSwitcher(gfx::NativeWindow parent, Profile* profile)
      // Why not GetOriginalProfile(): an incognito window is not the window of
      // its original profile, so there no row is "This window" and picking the
      // original profile opens or focuses that profile's own window.
      : profiles_(ReadProfiles(profile->IsOffTheRecord() ? base::FilePath()
                                                         : profile->GetPath())) {
    candidates_.reserve(profiles_.size());
    for (const SwitcherProfile& p : profiles_) {
      candidates_.push_back({p.name, p.group});
    }

    delegate_ = std::make_unique<views::DialogDelegate>();
    delegate_->SetModalType(ui::mojom::ModalType::kWindow);
    delegate_->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    delegate_->SetTitle(std::u16string(kTitle));
    delegate_->SetShowCloseButton(true);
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
    search_->GetViewAccessibility().SetName(std::u16string(kSearchPlaceholder));

    auto* scroll =
        contents->AddChildView(std::make_unique<views::ScrollView>());
    scroll->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    // Why a fixed height: the dialog never resizes or jumps while typing.
    scroll->ClipHeightTo(kRowHeight * kVisibleRows, kRowHeight * kVisibleRows);
    rows_ = scroll->SetContents(std::make_unique<views::BoxLayoutView>());
    rows_->SetOrientation(views::BoxLayout::Orientation::kVertical);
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

    widget_ = base::WrapUnique(
        constrained_window::CreateBrowserModalDialogViews(delegate_.get(),
                                                          parent));
    // Why: Esc, the close button and the parent going away all call Close();
    // this makes them end in one place, CloseAndDelete().
    widget_->MakeCloseSynchronous(base::BindOnce(
        &QuickSwitcher::OnCloseRequested, weak_factory_.GetWeakPtr()));
    widget_observation_.Observe(widget_.get());
    widget_->Show();
  }
  QuickSwitcher(const QuickSwitcher&) = delete;
  QuickSwitcher& operator=(const QuickSwitcher&) = delete;

  ~QuickSwitcher() override {
    if (g_switcher == this) {
      g_switcher = nullptr;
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
    if (g_switcher == this) {
      g_switcher = nullptr;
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
      case ui::VKEY_PRIOR:
        Select(selected_ < kPageRows ? 0 : selected_ - kPageRows);
        return true;
      case ui::VKEY_NEXT:
        Select(selected_ + kPageRows);
        return true;
      case ui::VKEY_RETURN:
        OpenRow(selected_);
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
    if (g_switcher == this) {
      g_switcher = nullptr;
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
        FROM_HERE, base::BindOnce(&QuickSwitcher::CloseAndDelete,
                                  weak_factory_.GetWeakPtr()));
  }

  // Refills the list for the current search text and selects the best match.
  void Rebuild() {
    if (!rows_ || !search_) {
      return;
    }
    matches_ = RankMatches(candidates_, search_->GetText());
    // Why clear the pointers first: they must not dangle while the rows go.
    row_views_.clear();
    empty_ = nullptr;
    rows_->RemoveAllChildViews();
    const int set_size = static_cast<int>(matches_.size());
    for (size_t i = 0; i < matches_.size(); ++i) {
      row_views_.push_back(rows_->AddChildView(std::make_unique<RowView>(
          profiles_[matches_[i]],
          base::BindRepeating(&QuickSwitcher::OpenRowSoon,
                              weak_factory_.GetWeakPtr(), i),
          static_cast<int>(i) + 1, set_size)));
    }
    // W3: an empty state for "nothing matches" and for "no profiles at all".
    // Why a status role: a screen reader hears it while the focus stays in
    // the search field.
    if (matches_.empty()) {
      empty_ = rows_->AddChildView(std::make_unique<views::Label>(
          profiles_.empty() ? kNoProfiles : kNoMatch,
          views::style::CONTEXT_DIALOG_BODY_TEXT,
          views::style::STYLE_SECONDARY));
      empty_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      empty_->SetBorder(
          views::CreateEmptyBorder(gfx::Insets::VH(kSpacing, kSpacing)));
      empty_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
      // Why announce: the status row is new each time, and a screen reader
      // does not read a node that appears outside the focus; once per change
      // into the empty state, and not while the dialog is still being built.
      if (!was_empty_ && widget_) {
        search_->GetViewAccessibility().AnnouncePolitely(
            profiles_.empty() ? kNoProfiles : kNoMatch);
      }
    }
    was_empty_ = matches_.empty();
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
    row->ScrollViewToVisible();
    search_->GetViewAccessibility().SetActiveDescendant(*row);
  }

  // Why posted: a click or Enter arrives inside the row's or the field's own
  // event handler, and closing destroys those views.
  void OpenRowSoon(size_t row) {
    selected_ = row;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&QuickSwitcher::OpenSelectedAndClose,
                                  weak_factory_.GetWeakPtr(), row));
  }

  void OpenRow(size_t row) {
    if (row >= matches_.size()) {
      return;  // Nothing matches: Enter does nothing, the dialog stays.
    }
    OpenRowSoon(row);
  }

  // Closes the dialog first, so focus goes back to this window before a
  // different window takes it, then opens or focuses the profile's window.
  void OpenSelectedAndClose(size_t row) {
    if (closing_ || row >= matches_.size()) {
      return;
    }
    const SwitcherProfile& profile = profiles_[matches_[row]];
    const bool is_current = profile.is_current;
    const base::FilePath path = profile.path;
    CloseAndDelete();
    if (!is_current) {
      // Why always_create false: a profile with a window already open gets
      // that window focused instead of a second one.
      ::profiles::SwitchToProfile(path, /*always_create=*/false);
    }
  }

  const std::vector<SwitcherProfile> profiles_;
  std::vector<MatchCandidate> candidates_;
  std::vector<size_t> matches_;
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
  base::WeakPtrFactory<QuickSwitcher> weak_factory_{this};
};

}  // namespace

void ShowQuickProfileSwitcher(gfx::NativeWindow parent, Profile* profile) {
  if (!profile || !parent) {
    return;
  }
  if (g_switcher) {
    g_switcher->CloseAndDelete();
  }
  g_switcher = new QuickSwitcher(parent, profile);
}

}  // namespace eg::switcher
