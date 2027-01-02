// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-newtab-app>: chrome://eg-newtab, the new tab page of regular profiles
// (build 6, R1). The prototype's NEW TAB view: greeting, the search box that
// hands typing to the omnibox (B6-D8), shortcuts, most visited, and the
// Shields, Memory and Profiles cards. One GetPageData() call on load, then
// OnPageDataChanged events (rule W2).

import '/eg-shared/rail/eg_page_shell.js';
import '/eg-shared/rail/eg_toast.js';
import './google_bar.js';
import './shortcut_dialog.js';
import './tile_row.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {NewTabBrowserProxy} from './browser_proxy.js';
import type {NewTabPageData, NtpEngine, NtpProfile, NtpTile} from './eg_pages.mojom-webui.js';
import type {EgShortcutDialogElement, ShortcutSaveDetail} from './shortcut_dialog.js';
import type {ShortcutMoveDetail, TileRemoveDetail} from './tile_row.js';

// The profile limit of architecture section 4.1 ("N of 50 made").
export const MAX_PROFILES = 50;
// Avatars drawn in the Profiles card; the rest show as "+n".
export const MAX_AVATARS = 7;

const COLOR_RE = /^#[0-9a-f]{6}$/i;
const MINUTE_MS = 60 * 1000;

// <eg-toast> from webui/eg-rail.patch (build-6.md "Shared WebUI").
export interface ToastElement extends HTMLElement {
  show(message: string, actionLabel?: string): Promise<boolean>;
}

export interface WeekBar {
  // CSS height of the bar, "4%".."100%".
  height: string;
  isToday: boolean;
}

export interface EgNewtabAppElement {
  $: {
    dialog: EgShortcutDialogElement,
    search: HTMLInputElement,
    toast: ToastElement,
  };
}

export class EgNewtabAppElement extends CrLitElement {
  static get is() {
    return 'eg-newtab-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
      loadFailed_: {type: Boolean},
      now_: {type: Number},
      freeing_: {type: Boolean},
    };
  }

  // null is the loading state.
  protected accessor data_: NewTabPageData|null = null;
  protected accessor loadFailed_: boolean = false;
  // Updated once a minute for the date and time line.
  protected accessor now_: number = Date.now();
  protected accessor freeing_: boolean = false;

  private proxy_: NewTabBrowserProxy = NewTabBrowserProxy.getInstance();
  private listenerId_: number|null = null;
  private clockId_: number|null = null;
  // Waits for the next minute boundary before the 60 s interval starts.
  private clockAlignId_: number|null = null;

  override connectedCallback() {
    super.connectedCallback();
    this.listenerId_ =
        this.proxy_.callbackRouter.onPageDataChanged.addListener(
            (data: NewTabPageData) => this.setData_(data));
    this.proxy_.handler.getPageData()
        .then(({data}) => this.setData_(data))
        .catch(() => {
          this.loadFailed_ = true;
        });
    // One timeout to the next minute boundary, then one 60 s interval.
    this.clockAlignId_ = setTimeout(() => {
      this.clockAlignId_ = null;
      this.now_ = Date.now();
      this.clockId_ = setInterval(() => {
        this.now_ = Date.now();
      }, MINUTE_MS);
    }, MINUTE_MS - Date.now() % MINUTE_MS);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listenerId_ !== null) {
      this.proxy_.callbackRouter.removeListener(this.listenerId_);
      this.listenerId_ = null;
    }
    if (this.clockAlignId_ !== null) {
      clearTimeout(this.clockAlignId_);
      this.clockAlignId_ = null;
    }
    if (this.clockId_ !== null) {
      clearInterval(this.clockId_);
      this.clockId_ = null;
    }
  }

  protected isLoading_(): boolean {
    return this.data_ === null && !this.loadFailed_;
  }

  private setData_(data: NewTabPageData) {
    this.data_ = data;
    this.loadFailed_ = false;
  }

  // ---- Greeting -----------------------------------------------------------

  // B6-D24: the Google first name only, never the profile name.
  protected greeting_(): string {
    const hour = new Date(this.now_).getHours();
    const part = hour < 12 ? 'Good morning' :
        hour < 17          ? 'Good afternoon' :
                             'Good evening';
    const name = this.data_?.me.givenName.trim() ?? '';
    return name ? `${part}, ${name}` : part;
  }

  // "Friday, 1 January. 09:41. You are in Work."
  protected todayLine_(): string {
    const now = new Date(this.now_);
    const day = now.toLocaleDateString(
        'en-GB', {weekday: 'long', day: 'numeric', month: 'long'});
    const time = now.toLocaleTimeString(
        'en-GB', {hour: '2-digit', minute: '2-digit', hour12: false});
    const profile = this.data_?.me.name ?? '';
    return profile ? `${day}. ${time}. You are in ${profile}.` :
                     `${day}. ${time}.`;
  }

  // The ambient light and the avatar ring follow the profile colour.
  protected profileColor_(): string {
    const color = this.data_?.me.color ?? '';
    return COLOR_RE.test(color) ? color : '';
  }

  // Sets --eg-profile-color for the search box ring.
  protected pageStyle_(): string {
    const color = this.profileColor_();
    return color ? `--eg-profile-color: ${color}` : '';
  }

  protected me_(): NtpProfile|null {
    return this.data_ ? this.data_.me : null;
  }

  protected signedIn_(): boolean {
    return !!this.data_ && this.data_.googleSignedIn;
  }

  // ---- Search box (B6-D8) -------------------------------------------------

  protected engines_(): NtpEngine[] {
    return this.data_ ? this.data_.engines : [];
  }

  protected isEngine_(e: NtpEngine): boolean {
    return !!this.data_ && this.data_.engineId === e.id;
  }

  protected searchPlaceholder_(): string {
    const current = this.engines_().find(e => this.isEngine_(e));
    return current ? `Search with ${current.name} or type a web address` :
                     'Search or type a web address';
  }

  protected onEngineClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'] ?? '';
    if (!id || !this.data_ || this.data_.engineId === id) {
      return;
    }
    this.proxy_.handler.setSearchEngine(id).then(({success}) => {
      if (success && this.data_) {
        this.data_ = {...this.data_, engineId: id};
      }
    });
  }

  // The omnibox of this tab takes invisible focus, so every later key goes
  // straight to it and none cross an IPC (Chromium's fakebox model). A
  // keyboard focus (Tab, or Esc back from the omnibox) does not hand off, so
  // Tab still walks every control of the page.
  private handToOmnibox_(text: string) {
    this.proxy_.handler.focusOmnibox(text);
  }

  // A click or tap in the box.
  protected onSearchPointerdown_() {
    this.handToOmnibox_('');
  }

  // A key that reached the page (the box has keyboard focus, the omnibox
  // does not): a printable key or Enter hands off with the text so far plus
  // that key, so it is neither lost nor doubled.
  protected onSearchKeydown_(e: KeyboardEvent) {
    const printable =
        e.key.length === 1 && !e.ctrlKey && !e.metaKey && !e.altKey;
    if (!printable && e.key !== 'Enter') {
      return;
    }
    e.preventDefault();
    this.handToOmnibox_(this.$.search.value + (printable ? e.key : ''));
  }

  // IME typing (Hindi, CJK) starts a composition instead of a printable
  // keydown: hand off so the omnibox composes the text.
  protected onSearchCompositionstart_() {
    this.handToOmnibox_(this.$.search.value);
  }

  // A paste sends its text (B6-D8).
  protected onSearchPaste_(e: ClipboardEvent) {
    const text = e.clipboardData?.getData('text/plain') ?? '';
    e.preventDefault();
    this.handToOmnibox_(this.$.search.value + text);
  }

  // ---- Shortcuts and most visited -----------------------------------------

  protected shortcuts_(): NtpTile[] {
    return this.data_ ? this.data_.shortcuts : [];
  }

  protected mostVisited_(): NtpTile[] {
    return this.data_ ? this.data_.mostVisited : [];
  }

  protected onShortcutAdd_(e: CustomEvent<HTMLElement>) {
    this.$.dialog.showAdd(e.detail);
  }

  protected onShortcutEdit_(e: CustomEvent<{tile: NtpTile, from: HTMLElement}>) {
    this.$.dialog.showEdit(e.detail.tile, e.detail.from);
  }

  protected onShortcutSave_(e: CustomEvent<ShortcutSaveDetail>) {
    const {oldUrl, title, url} = e.detail;
    const request = oldUrl ?
        this.proxy_.handler.updateShortcut(oldUrl, title, url) :
        this.proxy_.handler.addShortcut(title, url);
    request.then(({success}) => this.$.dialog.saveDone(success))
        .catch(() => this.$.dialog.saveDone(false));
  }

  protected onShortcutMove_(e: CustomEvent<ShortcutMoveDetail>) {
    this.proxy_.handler.moveShortcut(e.detail.url, e.detail.index);
  }

  protected onTileRemove_(e: CustomEvent<TileRemoveDetail>) {
    const {kind, tile, index} = e.detail;
    if (kind === 'most-visited') {
      // The row unmounts with its last tile: keep focus on the page.
      if (this.mostVisited_().length === 1) {
        this.$.search.focus();
      }
      this.proxy_.handler.removeMostVisited(tile.url);
      this.$.toast.show(`Removed ${tile.title}`, 'Undo').then(undo => {
        if (undo) {
          this.proxy_.handler.undoRemoveMostVisited(tile.url);
        }
      });
      return;
    }
    this.proxy_.handler.removeShortcut(tile.url).then(({success}) => {
      if (!success) {
        return;
      }
      this.$.toast.show(`Removed ${tile.title}`, 'Undo').then(undo => {
        if (!undo) {
          return;
        }
        this.proxy_.handler.addShortcut(tile.title, tile.url)
            .then(({success}) => {
              if (success) {
                this.proxy_.handler.moveShortcut(tile.url, index);
              }
            });
      });
    });
  }

  // ---- Cards --------------------------------------------------------------

  protected weekTotal_(): string {
    return (this.data_?.shieldsWeekTotal ?? 0).toLocaleString('en-GB');
  }

  // Seven bars, oldest first, today last; height relative to the best day.
  protected weekBars_(): WeekBar[] {
    const days = (this.data_?.shieldsLast7Days ?? []).slice(-7);
    const max = Math.max(1, ...days);
    return days.map((n, i) => ({
                      height: `${Math.max(4, Math.round(n / max * 100))}%`,
                      isToday: i === days.length - 1,
                    }));
  }

  protected weekLabel_(): string {
    const days = (this.data_?.shieldsLast7Days ?? []).slice(-7);
    return `Blocked each day, oldest first: ${days.join(', ')}`;
  }

  protected memoryAvailable_(): boolean {
    return !!this.data_ && this.data_.memoryAvailable;
  }

  private static gb_(mb: number): string {
    return `${(mb / 1000).toFixed(2)} GB`;
  }

  protected memoryTotal_(): string {
    return EgNewtabAppElement.gb_(this.data_?.memoryTotalMb ?? 0);
  }

  protected memoryBudget_(): string {
    return EgNewtabAppElement.gb_(this.data_?.memoryBudgetMb ?? 0);
  }

  protected memoryShared_(): number {
    return this.data_?.memorySharedMb ?? 0;
  }

  protected hasBudget_(): boolean {
    return !!this.data_ && this.data_.memoryBudgetMb > 0;
  }

  protected overBudget_(): boolean {
    return this.hasBudget_() && !!this.data_ &&
        this.data_.memoryTotalMb > this.data_.memoryBudgetMb;
  }

  protected memoryNow_(): number {
    return this.data_ ?
        Math.min(this.data_.memoryTotalMb, this.data_.memoryBudgetMb) :
        0;
  }

  protected memoryBudgetMb_(): number {
    return this.data_?.memoryBudgetMb ?? 0;
  }

  // Only transform animates (design rule 2).
  protected meterScale_(): string {
    if (!this.hasBudget_() || !this.data_) {
      return 'scaleX(0)';
    }
    const ratio =
        Math.min(1, this.data_.memoryTotalMb / this.data_.memoryBudgetMb);
    return `scaleX(${ratio.toFixed(3)})`;
  }

  protected onFreeMemoryClick_() {
    if (this.freeing_) {
      return;
    }
    this.freeing_ = true;
    this.proxy_.handler.freeMemoryNow()
        .then(({tabsSlept}) => {
          this.$.toast.show(
              tabsSlept === 0   ? 'No tabs could be put to sleep' :
                  tabsSlept === 1 ? '1 tab put to sleep' :
                                    `${tabsSlept} tabs put to sleep`);
        })
        .finally(() => {
          this.freeing_ = false;
        });
  }

  protected openProfiles_(): NtpProfile[] {
    return this.data_ ? this.data_.openProfiles : [];
  }

  protected shownAvatars_(): NtpProfile[] {
    return this.openProfiles_().slice(0, MAX_AVATARS);
  }

  protected moreAvatars_(): number {
    return Math.max(0, this.openProfiles_().length - MAX_AVATARS);
  }

  protected profileCount_(): number {
    return this.data_?.profileCount ?? 0;
  }

  protected maxProfiles_(): number {
    return MAX_PROFILES;
  }

  protected hasPhoto_(p: NtpProfile): boolean {
    return p.avatarDataUrl.startsWith('data:image/');
  }

  protected initial_(p: NtpProfile): string {
    return (p.name.trim()[0] ?? '?').toUpperCase();
  }

  protected avatarStyle_(p: NtpProfile): string {
    return COLOR_RE.test(p.color) ? `--eg-profile-color: ${p.color}` : '';
  }

  protected onAvatarClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'] ?? '';
    if (id) {
      this.proxy_.handler.openProfile(id);
    }
  }

  protected onSwitchProfileClick_() {
    this.proxy_.handler.openProfilePicker();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-newtab-app': EgNewtabAppElement;
  }
}

customElements.define(EgNewtabAppElement.is, EgNewtabAppElement);
