// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgProfilesAppElement} from './eg_profiles_app.js';

export function getHtml(this: EgProfilesAppElement) {
  // clang-format off
  return html`
<main class="page">
  <h1>Profiles</h1>
  ${this.data_ === null ? html`<p class="muted" role="status">Loading…</p>` :
    html`<p class="muted">${this.data_.profiles.length} profiles</p>`}
</main>`;
  // clang-format on
}
