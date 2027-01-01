// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of chrome://eg-memory (P3-17). Every list has loading, empty and
// error states (rule W3); every control has a name (rule W4).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgMemoryAppElement} from './app.js';
import type {ProfileMemory, SleepingTab} from './eg_pages.mojom-webui.js';

export function getHtml(this: EgMemoryAppElement) {
  // clang-format off
  return html`
<main class="eg-page eg-stack" aria-busy="${this.loadState_ === 'loading'}">
  <header class="eg-row">
    <h1>Memory</h1>
    <button class="eg-btn eg-btn--primary" id="free"
        @click="${this.onFreeMemoryClick_}"
        ?disabled="${this.loadState_ !== 'ready'}"
        aria-busy="${this.freeing_}">
      ${this.freeing_ ? 'Freeing memory…' : 'Free memory now'}
    </button>
  </header>
  <p class="eg-muted" role="status" aria-live="polite">${this.status_}</p>

  ${this.loadState_ === 'loading' ? html`
    <p class="eg-loading">Loading memory use…</p>` : ''}
  ${this.loadState_ === 'failed' ? html`
    <p class="eg-failed" role="alert">
      Memory use could not be read. Reload the page to try again.
    </p>` : ''}

  ${this.data_ ? html`
  <section class="eg-panel eg-stack" aria-labelledby="total-title">
    <h2 id="total-title">Total</h2>
    ${this.data_.metricsAvailable ? html`
      <p>
        <strong>${this.data_.totalMb} MB</strong>
        ${this.data_.budgetMb && this.data_.budgetEnabled ?
            html`<span class="eg-muted">
              of ${this.data_.budgetMb} MB budget</span>` :
            ''}
      </p>
      ${this.data_.budgetMb && this.data_.budgetEnabled ? html`
        <div class="eg-meter" role="meter" aria-label="Memory against budget"
            aria-valuemin="0" aria-valuemax="${this.data_.budgetMb}"
            aria-valuenow="${Math.min(this.data_.totalMb, this.data_.budgetMb)}"
            data-level="${this.meterLevel_()}">
          <span style="transform: ${this.meterScale_()}"></span>
        </div>` : ''}` : html`
      <p class="eg-muted">Memory numbers are not available right now.</p>`}
  </section>

  <section class="eg-stack" aria-labelledby="profiles-title">
    <h2 id="profiles-title">Profiles</h2>
    ${this.data_.profiles.length ? html`
      <ul class="eg-list">
        ${this.data_.profiles.map((p: ProfileMemory) => html`
          <li>
            <span class="eg-profile-dot" style="${this.dotStyle_(p.color)}"
                aria-hidden="true"></span>
            <span>${p.name}${p.isCurrent ?
                html` <span class="eg-muted">(this profile)</span>` : ''}</span>
            <span class="eg-muted">
              ${p.tabCount} ${p.tabCount === 1 ? 'tab' : 'tabs'},
              ${p.sleepingTabCount} sleeping
            </span>
            <strong>${this.metricsAvailable_() ? `${p.memoryMb} MB` : ''}</strong>
          </li>`)}
      </ul>` : html`
      <p class="eg-empty">No profiles are open.</p>`}
  </section>

  <section class="eg-stack" aria-labelledby="sleeping-title">
    <h2 id="sleeping-title">Sleeping tabs</h2>
    ${this.data_.sleepingTabs.length ? html`
      <ul class="eg-list">
        ${this.data_.sleepingTabs.map((t: SleepingTab) => html`
          <li class="eg-sleeping">
            <span>${t.title || t.host}</span>
            <span class="eg-muted">${t.host}</span>
            <span class="eg-muted">${this.profileName_(t.egProfileId)}</span>
          </li>`)}
      </ul>` : html`
      <p class="eg-empty">
        No tabs are sleeping. Tabs you have not used for a while sleep on
        their own and wake when you open them.
      </p>`}
  </section>` : ''}
</main>`;
  // clang-format on
}
