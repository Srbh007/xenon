// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of <eg-page-shell>: ambient layer, rail and the main glass panel.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgPageShellElement} from './eg_page_shell.js';

export function getHtml(this: EgPageShellElement) {
  // clang-format off
  return html`
<div class="ambient" aria-hidden="true"></div>
<div class="frame">
  <eg-rail class="side" current="${this.current}"></eg-rail>
  <main class="main g1">
    <slot></slot>
  </main>
</div>`;
  // clang-format on
}
