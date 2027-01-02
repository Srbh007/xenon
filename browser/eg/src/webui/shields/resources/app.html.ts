// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of chrome://eg-shields (P3-17, B6 R7): the prototype's SHIELDS
// screen inside the shared page shell. Every list has loading, empty and
// error states (rule W3); every control has a name (rule W4).

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {DefaultRow, EgShieldsAppElement, ListRow, StatCard} from './app.js';
import type {ShieldsSite} from './eg_pages.mojom-webui.js';

export function getHtml(this: EgShieldsAppElement) {
  // clang-format off
  return html`
<eg-page-shell current="shields">
<div class="page" aria-busy="${this.loadState_ === 'loading'}">
  <h1>Shields</h1>
  <p class="lead">
    Ad and tracker blocking built into Xenon. Nothing to install, and it
    stops requests before they leave the browser.
  </p>
  <p class="status" role="status" aria-live="polite">${this.status_}</p>

  ${this.loadState_ === 'loading' ? html`
    <p class="state">Loading Shields…</p>` : ''}
  ${this.loadState_ === 'failed' ? html`
    <p class="state state--failed" role="alert">
      Shields settings could not be read. Reload the page to try again.
    </p>` : ''}

  ${this.data_ ? html`
  <ul class="stats" aria-label="Shields in numbers">
    ${this.stats_().map((card: StatCard) => html`
      <li class="card stat">
        <span class="stat-value">${card.value}</span>
        <span class="stat-label">${card.label}</span>
      </li>`)}
  </ul>
  ${!this.countsAvailable_() ? html`
    <p class="note">Blocked counts appear once the blocker is running.</p>` : ''}

  <div class="grid">
    <section class="card" aria-labelledby="defaults-title">
      <h2 id="defaults-title">Defaults for every site</h2>
      <div class="row">
        <span class="row-text">
          <span class="row-label" id="level-label">Trackers and ads blocking</span>
          <span class="row-help">${this.levelHelp_()}</span>
        </span>
        <div class="seg" role="group" aria-labelledby="level-label">
          <button type="button" data-level="standard"
              aria-pressed="${this.shieldsOn_()}"
              @click="${this.onLevelClick_}">Standard</button>
          <button type="button" data-level="off"
              aria-pressed="${!this.shieldsOn_()}"
              @click="${this.onLevelClick_}">Off</button>
        </div>
      </div>
      ${this.defaultRows_().map((row: DefaultRow) => html`
        <button type="button" class="row row--switch" role="switch"
            aria-checked="${row.on}" data-key="${row.key}"
            @click="${this.onDefaultToggleClick_}">
          <span class="row-text">
            <span class="row-label">${row.label}</span>
            <span class="row-help">${row.help}</span>
          </span>
          <span class="sw" aria-hidden="true"><i></i></span>
        </button>`)}
      <div class="row">
        <span class="row-text">
          <span class="row-label">Block fingerprinting</span>
          <span class="row-help">
            Helium can add noise to what sites read about this PC. Change
            it in Privacy settings
          </span>
        </span>
        <a class="btn" href="chrome://settings/privacy"
            aria-label="Privacy settings for fingerprinting">Settings</a>
      </div>
    </section>

    <section class="card" aria-labelledby="lists-title">
      <h2 id="lists-title">Filter lists</h2>
      ${this.data_.filterLists.length ? html`
        ${this.listRows_().map((row: ListRow) => html`
          <button type="button" class="row row--switch" role="switch"
              aria-checked="${row.on}" data-id="${row.id}"
              @click="${this.onListToggleClick_}">
            <span class="row-text">
              <span class="row-label">${row.label}</span>
              <span class="row-help">${row.help}</span>
            </span>
            <span class="sw" aria-hidden="true"><i></i></span>
          </button>`)}
        <p class="note">${this.updateLabel_()}</p>` : html`
        <p class="state">No filter lists are set up.</p>`}
    </section>

    <section class="card" aria-labelledby="sites-title">
      <h2 id="sites-title">Sites with Shields off</h2>
      ${this.offSites_().length ? html`
        ${this.offSites_().map((site: ShieldsSite) => html`
          <div class="row">
            <span class="row-text">
              <span class="row-label">${site.origin}</span>
              <span class="row-help">${this.siteHelp_(site)}</span>
            </span>
            <button type="button" class="btn" data-origin="${site.origin}"
                aria-label="Turn Shields back on for ${site.origin}"
                @click="${this.onSiteResetClick_}">Turn back on</button>
          </div>`)}` : html`
        <p class="state">Shields are on for every site.</p>`}
      <form class="add" @submit="${this.onAddSiteSubmit_}">
        <label class="field-label" for="new-site">
          Turn Shields off for a site
        </label>
        <div class="add-row">
          <input class="input" id="new-site" type="text" inputmode="url"
              autocomplete="off" spellcheck="false"
              placeholder="electroglobal.in"
              .value="${this.newSite_}" @input="${this.onNewSiteInput_}"
              aria-invalid="${this.newSiteError_ !== ''}"
              aria-describedby="${this.newSiteError_ ? 'new-site-error' :
                                                       nothing}">
          <button class="btn btn--primary" type="submit">Turn off</button>
        </div>
        <span class="error" id="new-site-error">${this.newSiteError_}</span>
      </form>
    </section>

    ${this.strictSites_().length ? html`
      <section class="card" aria-labelledby="strict-title">
        <h2 id="strict-title">Sites with strict Shields</h2>
        ${!this.shieldsOn_() ? html`
          <p class="note">Shields are off, so these sites are not blocked
          either.</p>` : ''}
        ${this.strictSites_().map((site: ShieldsSite) => html`
          <div class="row">
            <span class="row-text">
              <span class="row-label">${site.origin}</span>
              <span class="row-help">${this.siteHelp_(site)}</span>
            </span>
            <button type="button" class="btn" data-origin="${site.origin}"
                aria-label="Use standard Shields for ${site.origin}"
                @click="${this.onSiteResetClick_}">Use standard</button>
          </div>`)}
      </section>` : ''}
  </div>` : ''}
</div>
</eg-page-shell>`;
  // clang-format on
}
