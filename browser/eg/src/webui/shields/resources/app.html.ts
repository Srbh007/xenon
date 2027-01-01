// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of chrome://eg-shields (P3-17). Every list has loading, empty and
// error states (rule W3); every control has a name (rule W4).

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgShieldsAppElement} from './app.js';
import {ShieldsMode} from './eg_pages.mojom-webui.js';
import type {FilterListInfo, ShieldsSite} from './eg_pages.mojom-webui.js';

const MODES: ShieldsMode[] =
    [ShieldsMode.kStandard, ShieldsMode.kStrict, ShieldsMode.kOff];

export function getHtml(this: EgShieldsAppElement) {
  const data = this.data_;
  // clang-format off
  return html`
<main class="eg-page eg-stack" aria-busy="${this.loadState_ === 'loading'}">
  <h1>Shields</h1>
  <p class="eg-muted" role="status" aria-live="polite">${this.status_}</p>

  ${this.loadState_ === 'loading' ? html`
    <p class="eg-loading">Loading Shields…</p>` : ''}
  ${this.loadState_ === 'failed' ? html`
    <p class="eg-failed" role="alert">
      Shields settings could not be read. Reload the page to try again.
    </p>` : ''}

  ${data ? html`
  <section class="eg-panel eg-stack" aria-labelledby="all-title">
    <h2 id="all-title">This profile</h2>
    <label class="eg-row">
      <input type="checkbox" role="switch" .checked="${data.enabled}"
          @change="${this.onEnabledChange_}">
      <span>Block ads and trackers</span>
    </label>
    <p class="eg-muted">
      ${data.countsAvailable ?
          `${data.blockedTotal} requests blocked since the browser started.` :
          'Blocked counts appear once the blocker is running.'}
    </p>
  </section>

  <section class="eg-stack" aria-labelledby="sites-title">
    <h2 id="sites-title">Sites</h2>
    <form class="eg-row" @submit="${this.onAddSiteSubmit_}">
      <div class="eg-field">
        <label class="eg-label" for="new-site">Turn Shields off for a site</label>
        <input class="eg-input" id="new-site" type="text" inputmode="url"
            autocomplete="off" spellcheck="false"
            .value="${this.newSite_}" @input="${this.onNewSiteInput_}"
            aria-invalid="${this.newSiteError_ !== ''}"
            aria-describedby="${this.newSiteError_ ? 'new-site-error' :
                                                     nothing}">
        <span class="eg-error" id="new-site-error">${this.newSiteError_}</span>
      </div>
      <button class="eg-btn eg-btn--primary" type="submit">Turn off</button>
    </form>
    ${this.rows_.length ? html`
      <ul class="eg-list">
        ${this.rows_.map((site: ShieldsSite) => html`
          <li>
            <span>${site.origin}</span>
            <select class="eg-input" aria-label="Shields for ${site.origin}"
                .value="${String(site.mode)}"
                @change="${(e: Event) => this.onSiteModeChange_(site, e)}">
              ${MODES.map(mode => html`
                <option value="${mode}" ?selected="${mode === site.mode}">
                  ${this.modeLabel_(mode)}
                </option>`)}
            </select>
            <span class="eg-muted">
              ${data.countsAvailable ? `${site.blockedCount} blocked` : ''}
            </span>
          </li>`)}
      </ul>` : html`
      <p class="eg-empty">
        Every site uses standard Shields. Sites you change show here.
      </p>`}
  </section>

  <section class="eg-stack" aria-labelledby="lists-title">
    <h2 id="lists-title">Filter lists</h2>
    <p class="eg-muted">
      Last update: ${this.dateLabel_(this.lastUpdate_())}.
      Lists update ${this.updateLabel_(data.updateHours)}.
    </p>
    ${data.filterLists.length ? html`
      <ul class="eg-list">
        ${data.filterLists.map((list: FilterListInfo) => html`
          <li>
            <span>${list.id}</span>
            <span class="eg-muted">${list.enabled ? 'On' : 'Off'}</span>
            <span class="eg-muted">
              ${list.sizeKb ? `${list.sizeKb} KB` : 'Not downloaded yet'}
            </span>
            <span class="eg-muted">${this.dateLabel_(list.lastUpdatedMs)}</span>
          </li>`)}
      </ul>` : html`
      <p class="eg-empty">No filter lists are set up.</p>`}
  </section>` : ''}
</main>`;
  // clang-format on
}
