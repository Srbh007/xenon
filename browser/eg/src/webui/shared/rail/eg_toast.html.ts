// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of <eg-toast>: a status live region that is always in the page (so
// screen readers announce each new message) holding the pill while shown.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgToastElement} from './eg_toast.js';

export function getHtml(this: EgToastElement) {
  // clang-format off
  return html`
<div class="region" role="status">
  ${this.open_ ? html`
    <div class="toast g3" @mouseenter="${this.onToastMouseenter_}"
        @mouseleave="${this.onToastMouseleave_}"
        @focusin="${this.onToastFocusin_}"
        @focusout="${this.onToastFocusout_}">
      <span class="badge" aria-hidden="true">
        <svg width="14" height="14" viewBox="0 0 24 24" fill="none"
            stroke="currentColor" stroke-width="2.5" stroke-linecap="round"
            stroke-linejoin="round" focusable="false">
          <path d="M20 6L9 17l-5-5"></path>
        </svg>
      </span>
      <span class="message">${this.message_}</span>
      ${this.actionLabel_ ? html`
        <button class="action" type="button" @click="${this.onActionClick_}">
          ${this.actionLabel_}
        </button>` : ''}
    </div>` : ''}
</div>`;
  // clang-format on
}
