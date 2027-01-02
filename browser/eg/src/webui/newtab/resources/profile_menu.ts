// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-profile-menu>: the menu under the profile photo of the Xenon bar (R1):
// photo, name, Google email (or "Not signed in to Google"), then Switch
// profile, Passwords, Settings and Add Google account ("Sign in to Google"
// first when the profile has no Google account). Fires `close` on Esc and
// after an item is used; <eg-google-bar> then puts focus back on the avatar.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {NewTabBrowserProxy} from './browser_proxy.js';
import type {NtpProfile} from './eg_pages.mojom-webui.js';
import {getCss} from './profile_menu.css.js';
import {getHtml} from './profile_menu.html.js';

export const PASSWORDS_URL = 'chrome://password-manager/passwords';
export const SETTINGS_URL = 'chrome://settings/';
export const ADD_ACCOUNT_URL = 'https://accounts.google.com/AddSession' +
    '?continue=https%3A%2F%2Fmail.google.com%2Fmail%2F';
export const SIGN_IN_URL = 'https://accounts.google.com/ServiceLogin' +
    '?continue=https%3A%2F%2Fmail.google.com%2Fmail%2F';

const PHOTO_RE = /^data:image\/(png|jpeg|webp|gif);base64,/;

export class EgProfileMenuElement extends CrLitElement {
  static get is() {
    return 'eg-profile-menu';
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
      open: {type: Boolean, reflect: true},
      signedIn: {type: Boolean},
    };
  }

  accessor me: NtpProfile|null = null;
  accessor open: boolean = false;
  accessor signedIn: boolean = false;

  protected readonly passwordsUrl_: string = PASSWORDS_URL;
  protected readonly settingsUrl_: string = SETTINGS_URL;
  protected readonly addAccountUrl_: string = ADD_ACCOUNT_URL;
  protected readonly signInUrl_: string = SIGN_IN_URL;

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    if (changedProperties.has('open') && this.open) {
      // Focus moves into the menu when it opens.
      const first = this.items_()[0];
      if (first) {
        first.focus();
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

  // The profile's Google email shows even when its Google cookies are gone
  // (an imported profile), so the user knows which account to sign in to.
  protected emailText_(): string {
    return this.me && this.me.email ? this.me.email : 'Not signed in to Google';
  }

  // Second line when there is an email but no Google sign-in.
  protected showSignedOutNote_(): boolean {
    return !this.signedIn && !!this.me && !!this.me.email;
  }

  protected onSwitchProfileClick_() {
    NewTabBrowserProxy.getInstance().handler.openProfilePicker();
    this.fire('close');
  }

  protected onMenuKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.preventDefault();
      e.stopPropagation();
      this.fire('close');
      return;
    }
    const items = this.items_();
    const index = items.indexOf(e.composedPath()[0] as HTMLElement);
    let next = -1;
    switch (e.key) {
      case 'ArrowDown':
        next = index < 0 ? 0 : (index + 1) % items.length;
        break;
      case 'ArrowUp':
        next = index <= 0 ? items.length - 1 : index - 1;
        break;
      case 'Home':
        next = 0;
        break;
      case 'End':
        next = items.length - 1;
        break;
      default:
        return;
    }
    e.preventDefault();
    const target = items[next];
    if (target) {
      target.focus();
    }
  }

  private items_(): HTMLElement[] {
    return Array.from(
        this.shadowRoot?.querySelectorAll<HTMLElement>('.item') ?? []);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-profile-menu': EgProfileMenuElement;
  }
}

customElements.define(EgProfileMenuElement.is, EgProfileMenuElement);
