// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of <eg-rail>: a vertical nav landmark with one link per Xenon page,
// each an icon (the prototype's line icons) over a 13 px label.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgRailElement, RailItem} from './eg_rail.js';

export function getHtml(this: EgRailElement) {
  // clang-format off
  return html`
<nav class="rail g1" aria-label="Xenon pages">
  ${this.items_.map((item: RailItem) => html`
    <a class="item ${item.cls}" href="${item.url}" data-route="${item.id}"
        aria-current="${item.ariaCurrent}">
      <svg class="icon" width="22" height="22" viewBox="0 0 24 24" fill="none"
          stroke="currentColor" stroke-width="1.75" stroke-linecap="round"
          stroke-linejoin="round" aria-hidden="true" focusable="false">
        <path d="${item.iconPath}"></path>
      </svg>
      <span class="label">${item.label}</span>
    </a>`)}
</nav>`;
  // clang-format on
}
