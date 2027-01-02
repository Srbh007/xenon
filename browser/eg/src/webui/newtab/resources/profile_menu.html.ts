// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgProfileMenuElement} from './profile_menu.js';

export function getHtml(this: EgProfileMenuElement) {
  // clang-format off
  return html`${this.open && this.me ? html`
<div class="menu g3" role="dialog" aria-labelledby="name"
    @keydown="${this.onMenuKeydown_}">
  <div class="head">
    <span class="avatar" aria-hidden="true">${this.hasPhoto_() ? html`
      <img class="photo" src="${this.me.avatarDataUrl}" alt="">` : html`
      <span class="initial">${this.initial_()}</span>`}
    </span>
    <p id="name" class="name">${this.me.name}</p>
    <p class="email">${this.emailText_()}</p>${
    this.showSignedOutNote_() ? html`
    <p class="email">Not signed in to Google</p>` : ''}
  </div>
  <ul class="items">${!this.signedIn ? html`
    <li><a class="item" href="${this.signInUrl_}">Sign in to Google</a></li>` : ''}
    <li>
      <button class="item" @click="${this.onSwitchProfileClick_}">
        Switch profile
      </button>
    </li>
    <li><a class="item" href="${this.passwordsUrl_}">Passwords</a></li>
    <li><a class="item" href="${this.settingsUrl_}">Settings</a></li>${
    this.signedIn ? html`
    <li><a class="item" href="${this.addAccountUrl_}">Add Google account</a></li>` : ''}
  </ul>
</div>` : ''}`;
  // clang-format on
}
