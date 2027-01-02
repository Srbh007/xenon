// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-google-bar>: the Xenon bar at the top right of chrome://eg-newtab (R1,
// B6-D9), like Chrome's: "Gmail", "Images", the Google apps grid and the
// profile photo in a ring of the profile colour, which opens
// <eg-profile-menu>. Links open in the same tab, as Chrome's bar does.

import './profile_menu.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import type {NtpProfile} from './eg_pages.mojom-webui.js';
import {getAppIconUrl, GOOGLE_APPS} from './google_apps.js';
import type {GoogleApp} from './google_apps.js';
import {getCss} from './google_bar.css.js';
import {getHtml} from './google_bar.html.js';

// Profile colours are "#RRGGBB" (eg_pages.mojom); anything else is ignored.
const COLOR_RE = /^#[0-9a-f]{6}$/i;
// Only an inline image may be shown as the photo (no network images).
const PHOTO_RE = /^data:image\/(png|jpeg|webp|gif);base64,/;
// The apps grid has 3 columns (arrow up and down move by a row).
const GRID_COLUMNS = 3;
// Letter tiles cycle through the 10 profile colour tokens (.c1 to .c10).
const TILE_COLORS = 10;

export class EgGoogleBarElement extends CrLitElement {
  static get is() {
    return 'eg-google-bar';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      me: {type: Object},
      signedIn: {type: Boolean},
      appsOpen_: {type: Boolean},
      menuOpen_: {type: Boolean},
      brokenIcons_: {type: Array},
    };
  }

  // null until the page data arrives.
  accessor me: NtpProfile|null = null;
  accessor signedIn: boolean = false;
  protected accessor appsOpen_: boolean = false;
  protected accessor menuOpen_: boolean = false;
  // Ids of the apps with no icon in the favicon database (letter tile).
  protected accessor brokenIcons_: string[] = [];

  protected readonly apps_: GoogleApp[] = GOOGLE_APPS;

  private readonly onDocumentPointerDown_ = (e: PointerEvent) =>
      this.closeOnOutsidePointer_(e);

  override connectedCallback() {
    super.connectedCallback();
    document.addEventListener('pointerdown', this.onDocumentPointerDown_);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    document.removeEventListener('pointerdown', this.onDocumentPointerDown_);
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    if (changedProperties.has('me')) {
      // Why a custom property set from script: the ring colour is data, and
      // CSSOM writes are not inline style attributes (no CSP 'unsafe-inline').
      const color = this.me && COLOR_RE.test(this.me.color) ? this.me.color :
                                                              '';
      if (color) {
        this.style.setProperty('--eg-profile-color', color);
      } else {
        this.style.removeProperty('--eg-profile-color');
      }
    }
  }

  protected hasPhoto_(): boolean {
    return !!this.me && PHOTO_RE.test(this.me.avatarDataUrl);
  }

  protected initial_(): string {
    const name = this.me ? (this.me.givenName || this.me.name).trim() : '';
    const first = Array.from(name)[0];
    return first ? first.toLocaleUpperCase() : '';
  }

  protected avatarLabel_(): string {
    if (!this.me) {
      return '';
    }
    if (this.me.email) {
      const label = `Google account: ${this.me.name} (${this.me.email})`;
      return this.signedIn ? label : `${label}, not signed in`;
    }
    return `Profile ${this.me.name}`;
  }

  protected isIconBroken_(app: GoogleApp): boolean {
    return this.brokenIcons_.includes(app.id);
  }

  protected iconUrl_(app: GoogleApp): string {
    return getAppIconUrl(app);
  }

  protected tileClass_(app: GoogleApp): string {
    return `icon c${(this.apps_.indexOf(app) % TILE_COLORS) + 1}`;
  }

  protected onAppIconError_(e: Event) {
    const id = (e.target as HTMLElement).dataset['id'];
    if (id && !this.brokenIcons_.includes(id)) {
      this.brokenIcons_ = [...this.brokenIcons_, id];
    }
  }

  protected async onAppsButtonClick_() {
    if (this.appsOpen_) {
      this.appsOpen_ = false;
      return;
    }
    this.menuOpen_ = false;
    this.appsOpen_ = true;
    await this.updateComplete;
    const tiles = this.appTiles_();
    if (tiles[0]) {
      tiles[0].focus();
    }
  }

  // Esc anywhere in the apps area (grid or its button) closes the grid.
  protected onAppsWrapKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape' && this.appsOpen_) {
      e.preventDefault();
      e.stopPropagation();
      this.closeApps_(/* restoreFocus= */ true);
    }
  }

  // Esc on the avatar while the menu is open closes it (inside the menu,
  // <eg-profile-menu> handles Esc and fires `close`).
  protected onAccountWrapKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape' && this.menuOpen_) {
      e.preventDefault();
      e.stopPropagation();
      this.onMenuClose_();
    }
  }

  protected onAppsKeydown_(e: KeyboardEvent) {
    const tiles = this.appTiles_();
    const index = tiles.indexOf(e.composedPath()[0] as HTMLElement);
    if (index < 0) {
      return;
    }
    let next = index;
    switch (e.key) {
      case 'ArrowRight':
        next = index + 1;
        break;
      case 'ArrowLeft':
        next = index - 1;
        break;
      case 'ArrowDown':
        next = index + GRID_COLUMNS;
        break;
      case 'ArrowUp':
        next = index - GRID_COLUMNS;
        break;
      case 'Home':
        next = 0;
        break;
      case 'End':
        next = tiles.length - 1;
        break;
      default:
        return;
    }
    e.preventDefault();
    const target = tiles[Math.min(Math.max(next, 0), tiles.length - 1)];
    if (target) {
      target.focus();
    }
  }

  protected onAvatarClick_() {
    this.appsOpen_ = false;
    this.menuOpen_ = !this.menuOpen_;
  }

  // The menu asks to close (Esc, or an item was used): focus goes back to the
  // avatar.
  protected onMenuClose_() {
    this.menuOpen_ = false;
    this.focusById_('avatarButton');
  }

  // Tab moving focus out of a popover closes it, as Chrome's bar does.
  protected onAppsFocusout_(e: FocusEvent) {
    if (this.appsOpen_ && !this.holdsFocus_(e, '#appsWrap')) {
      this.appsOpen_ = false;
    }
  }

  protected onAccountFocusout_(e: FocusEvent) {
    if (this.menuOpen_ && !this.holdsFocus_(e, '#accountWrap')) {
      this.menuOpen_ = false;
    }
  }

  // True when the element getting focus is inside `selector`; null (focus
  // left the page, or a click on nothing focusable) counts as inside so the
  // outside-press rule decides.
  private holdsFocus_(e: FocusEvent, selector: string): boolean {
    const next = e.relatedTarget;
    const wrap = this.shadowRoot?.querySelector(selector);
    return next === null ||
        (!!wrap && next instanceof Node && wrap.contains(next));
  }

  private closeApps_(restoreFocus: boolean) {
    this.appsOpen_ = false;
    if (restoreFocus) {
      this.focusById_('appsButton');
    }
  }

  // A press outside an open popover (and its button) closes it; focus stays
  // where the user put it.
  private closeOnOutsidePointer_(e: PointerEvent) {
    if (!this.appsOpen_ && !this.menuOpen_) {
      return;
    }
    const path = e.composedPath();
    const appsWrap = this.shadowRoot?.querySelector('#appsWrap');
    const accountWrap = this.shadowRoot?.querySelector('#accountWrap');
    if (this.appsOpen_ && (!appsWrap || !path.includes(appsWrap))) {
      this.closeApps_(/* restoreFocus= */ false);
    }
    if (this.menuOpen_ && (!accountWrap || !path.includes(accountWrap))) {
      this.menuOpen_ = false;
    }
  }

  private appTiles_(): HTMLElement[] {
    return Array.from(
        this.shadowRoot?.querySelectorAll<HTMLElement>('#apps .tile') ?? []);
  }

  private focusById_(id: string) {
    const el = this.shadowRoot?.querySelector<HTMLElement>(`#${id}`);
    if (el) {
      el.focus();
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-google-bar': EgGoogleBarElement;
  }
}

customElements.define(EgGoogleBarElement.is, EgGoogleBarElement);
