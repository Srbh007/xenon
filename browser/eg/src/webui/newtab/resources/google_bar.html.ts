// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgGoogleBarElement} from './google_bar.js';
import type {GoogleApp} from './google_apps.js';

export function getHtml(this: EgGoogleBarElement) {
  // clang-format off
  return html`
<nav class="bar" aria-label="Google">
  <a class="link" href="https://mail.google.com/mail/">Gmail</a>
  <a class="link" href="https://www.google.com/imghp">Images</a>
  <div id="appsWrap" class="anchor" @focusout="${this.onAppsFocusout_}"
      @keydown="${this.onAppsWrapKeydown_}">
    <button id="appsButton" class="icon-btn" aria-label="Google apps"
        aria-haspopup="dialog"
        aria-expanded="${this.appsOpen_ ? 'true' : 'false'}"
        @click="${this.onAppsButtonClick_}">
      <svg class="dots" viewBox="0 0 24 24" aria-hidden="true"
          focusable="false">
        <circle cx="5" cy="5" r="2"></circle>
        <circle cx="12" cy="5" r="2"></circle>
        <circle cx="19" cy="5" r="2"></circle>
        <circle cx="5" cy="12" r="2"></circle>
        <circle cx="12" cy="12" r="2"></circle>
        <circle cx="19" cy="12" r="2"></circle>
        <circle cx="5" cy="19" r="2"></circle>
        <circle cx="12" cy="19" r="2"></circle>
        <circle cx="19" cy="19" r="2"></circle>
      </svg>
    </button>
    ${this.appsOpen_ ? html`
    <div id="apps" class="popover g3" role="dialog" aria-label="Google apps"
        @keydown="${this.onAppsKeydown_}">
      <ul class="grid">
        ${this.apps_.map((app: GoogleApp) => html`
        <li>
          <a class="tile" href="${app.url}">
            <span class="${this.tileClass_(app)}" aria-hidden="true">${
              this.isIconBroken_(app) ? html`
              <span class="letter">${app.letter}</span>` : html`
              <img class="favicon" src="${this.iconUrl_(app)}" alt=""
                  data-id="${app.id}" @error="${this.onAppIconError_}">`}
            </span>
            <span class="name">${app.name}</span>
          </a>
        </li>`)}
      </ul>
    </div>` : ''}
  </div>
  ${this.me ? html`
  <div id="accountWrap" class="anchor"
      @focusout="${this.onAccountFocusout_}"
      @keydown="${this.onAccountWrapKeydown_}">
    <button id="avatarButton" class="avatar-btn"
        aria-label="${this.avatarLabel_()}" aria-haspopup="dialog"
        aria-expanded="${this.menuOpen_ ? 'true' : 'false'}"
        @click="${this.onAvatarClick_}">${this.hasPhoto_() ? html`
      <img class="photo" src="${this.me.avatarDataUrl}" alt="">` : html`
      <span class="initial" aria-hidden="true">${this.initial_()}</span>`}
    </button>
    <eg-profile-menu id="menu" .me="${this.me}" .signedIn="${this.signedIn}"
        .open="${this.menuOpen_}" @close="${this.onMenuClose_}">
    </eg-profile-menu>
  </div>` : ''}
</nav>`;
  // clang-format on
}
