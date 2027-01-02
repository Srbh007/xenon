// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of chrome://eg-newtab: the prototype's NEW TAB view inside the
// shared page shell (ambient light, rail, glass panel). Every control has a
// name (rule W4).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgNewtabAppElement, WeekBar} from './app.js';
import type {NtpEngine, NtpProfile} from './eg_pages.mojom-webui.js';

export function getHtml(this: EgNewtabAppElement) {
  // clang-format off
  return html`
<eg-page-shell current="newtab" .profileColor="${this.profileColor_()}">
  <div class="page" style="${this.pageStyle_()}">
    <div class="topbar">${this.me_() ? html`
      <eg-google-bar .me="${this.me_()}" .signedIn="${this.signedIn_()}">
      </eg-google-bar>` : ''}
    </div>

    <header class="hello">
      <h1>${this.greeting_()}</h1>
      <p class="today">${this.todayLine_()}</p>
    </header>

    <div class="search">
      <div class="seg" role="group" aria-label="Search engine">
        ${this.engines_().map((e: NtpEngine) => html`
          <button class="seg-btn" data-id="${e.id}"
              aria-pressed="${this.isEngine_(e)}"
              @click="${this.onEngineClick_}">${e.name}</button>`)}
      </div>
      <input id="search" class="search-input" type="text"
          aria-label="Search the web"
          placeholder="${this.searchPlaceholder_()}" autocomplete="off"
          spellcheck="false" @pointerdown="${this.onSearchPointerdown_}"
          @keydown="${this.onSearchKeydown_}"
          @compositionstart="${this.onSearchCompositionstart_}"
          @paste="${this.onSearchPaste_}">
      <kbd class="kbd" aria-hidden="true">Enter</kbd>
    </div>

    ${this.loadFailed_ ? html`
      <p class="failed" role="alert">
        Could not load this page's data. Open a new tab to try again.</p>` : ''}

    <eg-tile-row kind="shortcuts" .tiles="${this.shortcuts_()}"
        ?loading="${this.isLoading_()}"
        @shortcut-add="${this.onShortcutAdd_}"
        @shortcut-edit="${this.onShortcutEdit_}"
        @shortcut-move="${this.onShortcutMove_}"
        @tile-remove="${this.onTileRemove_}">
    </eg-tile-row>

    ${this.mostVisited_().length ? html`
      <eg-tile-row kind="most-visited" .tiles="${this.mostVisited_()}"
          @tile-remove="${this.onTileRemove_}">
      </eg-tile-row>` : ''}

    ${this.data_ ? html`
    <div class="cards">
      <section class="card" aria-labelledby="shields-title">
        <div class="card-head">
          <svg class="icon accent" viewBox="0 0 24 24" aria-hidden="true">
            <path d="M12 3l8 3v6c0 5-3.5 8-8 9-4.5-1-8-4-8-9V6z"></path>
          </svg>
          <h2 id="shields-title">Shields this week</h2>
        </div>
        <div>
          <div class="big num">${this.weekTotal_()}</div>
          <div class="small">ads and trackers blocked</div>
        </div>
        <div class="week" role="img" aria-label="${this.weekLabel_()}">
          ${this.weekBars_().map((w: WeekBar) => html`
            <span class="day ${w.isToday ? 'today' : ''}"
                style="height: ${w.height}"></span>`)}
        </div>
      </section>

      <section class="card" aria-labelledby="memory-title">
        <div class="card-head">
          <svg class="icon ${this.overBudget_() ? 'warn' : 'accent'}"
              viewBox="0 0 24 24" aria-hidden="true">
            <path d="M6 6h12v12H6zM9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4"></path>
          </svg>
          <h2 id="memory-title">Memory</h2>
        </div>
        ${this.memoryAvailable_() ? html`
          <div>
            <div class="big num ${this.overBudget_() ? 'warn' : ''}">
              ${this.memoryTotal_()}</div>
            ${this.hasBudget_() ? html`
              <div class="small">of your ${this.memoryBudget_()} budget</div>` : ''}
          </div>
          ${this.hasBudget_() ? html`
            <div class="meter ${this.overBudget_() ? 'warn' : ''}" role="meter"
                aria-label="Memory against budget" aria-valuemin="0"
                aria-valuemax="${this.memoryBudgetMb_()}"
                aria-valuenow="${this.memoryNow_()}">
              <span style="transform: ${this.meterScale_()}"></span>
            </div>` : ''}
          <div class="small">Shared (browser, GPU, network)
            <strong class="num">${this.memoryShared_()} MB</strong></div>` : html`
          <div>
            <div class="big">Measuring…</div>
            <div class="small">Memory numbers appear in a few seconds.</div>
          </div>`}
        <button class="ghost" ?disabled="${this.freeing_}"
            aria-busy="${this.freeing_}" @click="${this.onFreeMemoryClick_}">
          <svg class="icon-sm" viewBox="0 0 24 24" aria-hidden="true">
            <path d="M13 2L3 14h9l-1 8 10-12h-9z"></path>
          </svg>
          Free memory now
        </button>
      </section>

      <section class="card" aria-labelledby="profiles-title">
        <div class="card-head">
          <svg class="icon accent" viewBox="0 0 24 24" aria-hidden="true">
            <path d="M16 19v-1a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v1M9 10a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7M22 19v-1a4 4 0 0 0-3-3.9M16 3.1a3.5 3.5 0 0 1 0 6.8"></path>
          </svg>
          <h2 id="profiles-title">Profiles</h2>
        </div>
        <div>
          <div class="big num">${this.openProfiles_().length}</div>
          <div class="small">open now, ${this.profileCount_()} of
            ${this.maxProfiles_()} made</div>
        </div>
        ${this.openProfiles_().length ? html`
        <div class="avatars">
          ${this.shownAvatars_().map((p: NtpProfile) => html`
            <button class="avatar" data-id="${p.egProfileId}"
                style="${this.avatarStyle_(p)}" title="${p.name}"
                aria-label="Open ${p.name}" @click="${this.onAvatarClick_}">
              ${this.hasPhoto_(p) ? html`
                <img src="${p.avatarDataUrl}" alt="">` : html`
                <span aria-hidden="true">${this.initial_(p)}</span>`}
            </button>`)}
          ${this.moreAvatars_() ? html`
            <span class="avatar more num">+${this.moreAvatars_()}</span>` : ''}
        </div>` : ''}
        <button class="ghost" @click="${this.onSwitchProfileClick_}">
          Switch profile
        </button>
      </section>
    </div>` : ''}
    ${this.isLoading_() ? html`
    <p class="loading" role="status">Loading…</p>` : ''}

    <p class="footer">No ads, sponsored tiles or news feed.</p>
  </div>
</eg-page-shell>
<eg-shortcut-dialog id="dialog" @shortcut-save="${this.onShortcutSave_}">
</eg-shortcut-dialog>
<eg-toast id="toast"></eg-toast>`;
  // clang-format on
}
