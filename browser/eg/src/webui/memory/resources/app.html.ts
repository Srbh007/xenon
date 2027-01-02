// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Markup of chrome://eg-memory (P3-17, build 6): the prototype's MEMORY
// layout. Every list has loading, empty and error states (rule W3); every
// control has a name and is a real button or input (rule W4).

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgMemoryAppElement, MemoryChoice, MemoryRow, MemorySegment} from './app.js';
import type {SleepingTab} from './eg_pages.mojom-webui.js';

export function getHtml(this: EgMemoryAppElement) {
  // clang-format off
  return html`
<eg-page-shell current="memory">
<div class="mem" aria-busy="${this.loadState_ === 'loading'}">
  <header class="mem-head">
    <h1 class="mem-title">Memory</h1>
    <p class="mem-lede">
      Xenon keeps every open profile inside one budget. Tabs you haven't used
      for a while go to sleep and wake the moment you click them.
    </p>
  </header>
  <p class="mem-status" role="status" aria-live="polite">${this.status_}</p>

  ${this.loadState_ === 'loading' ? html`
    <p class="eg-loading">Loading memory use…</p>` : ''}
  ${this.loadState_ === 'failed' ? html`
    <p class="eg-failed" role="alert">
      Memory use could not be read. Reload the page to try again.
    </p>` : ''}

  ${this.data_ ? html`
  <section class="eg-panel mem-top" aria-label="Memory in use">
    <div class="mem-top-row">
      <div>
        ${this.data_.metricsAvailable ? html`
          <p class="mem-total eg-num">
            ${this.totalLabel_}
            ${this.showBudget_ ? html`
              <span class="mem-of">of ${this.budgetLabel_}</span>` : ''}
          </p>
          <p class="mem-line">${this.stateLine_}. ${this.sleepLine_}.</p>` : html`
          <p class="mem-line">
            Memory numbers are not available right now. ${this.sleepLine_}.
          </p>`}
      </div>
      <button class="eg-btn eg-btn--primary mem-free" id="free"
          @click="${this.onFreeMemoryClick_}"
          ?disabled="${this.loadState_ !== 'ready'}"
          aria-busy="${this.freeing_}">
        ${this.freeing_ ? 'Freeing memory…' : 'Free memory now'}
      </button>
    </div>
    ${this.data_.metricsAvailable ? html`
      <div class="mem-bar" role="img" aria-label="${this.barLabel_}">
        ${this.segments_.map((s: MemorySegment) => html`
          <span class="mem-seg ${s.shared ? 'mem-seg--shared' : ''}"
              style="${s.style}" title="${s.name}"></span>`)}
      </div>
      <ul class="mem-legend">
        ${this.segments_.map((s: MemorySegment) => html`
          <li>
            <span class="mem-key ${s.shared ? 'mem-seg--shared' : ''}"
                style="${s.style}" aria-hidden="true"></span>
            ${s.name} <span class="eg-num mem-dim">${s.mbLabel}</span>
          </li>`)}
      </ul>` : ''}
  </section>

  <div class="mem-grid">
    <section class="eg-panel" aria-labelledby="profiles-title">
      <h2 class="mem-h2" id="profiles-title">By profile</h2>
      <ul class="mem-rows">
        ${this.data_.metricsAvailable ? html`
          <li class="mem-row">
            <span class="mem-av mem-av--shared" aria-hidden="true"></span>
            <div class="mem-row-main">
              <div class="mem-row-top">
                <span>Shared (browser, GPU, network)</span>
                <span class="eg-num mem-dim">${this.sharedLabel_}</span>
              </div>
              <span class="mem-help">
                Used by every profile; not counted twice
              </span>
            </div>
          </li>` : ''}
        ${this.rows_.map((r: MemoryRow) => html`
          <li class="mem-row" style="${r.style}">
            <span class="mem-av" aria-hidden="true">${r.initial}</span>
            <div class="mem-row-main">
              <div class="mem-row-top">
                <span>${r.name}${r.isCurrent ? html`
                  <span class="mem-dim">(this profile)</span>` : ''}</span>
                <span class="eg-num mem-dim">${r.mbLabel}</span>
              </div>
              ${r.mbLabel ? html`
                <div class="mem-meter" aria-hidden="true"><span></span></div>` :
                ''}
              <span class="mem-help">${r.tabsLabel}</span>
            </div>
          </li>`)}
      </ul>
      ${!this.rows_.length ? html`
        <p class="eg-empty">No profiles are open.</p>` : ''}
    </section>

    <section class="eg-panel mem-settings" aria-labelledby="sleep-title">
      <h2 class="mem-h2" id="sleep-title">How sleeping works</h2>

      <div class="mem-field">
        <label class="mem-label-row" for="budget">
          <span>Memory budget</span>
          <span class="eg-num">${this.budgetLabel_}</span>
        </label>
        <input id="budget" class="mem-range" type="range"
            min="${this.budgetMinMb_}" max="${this.budgetMaxMb_}"
            step="${this.budgetStepMb_}" .value="${String(this.budgetValue_)}"
            aria-valuetext="${this.budgetLabel_}"
            aria-describedby="budget-help"
            @input="${this.onBudgetInput_}">
        <span class="mem-help" id="budget-help">
          Above the budget, the longest-idle tabs sleep first.
        </span>
      </div>

      <div class="mem-field">
        <span class="mem-label-row" id="awake-label">Tabs awake at once</span>
        <div class="mem-seg-ctl" role="group" aria-labelledby="awake-label">
          ${this.awakeChoices_.map((c: MemoryChoice) => html`
            <button class="mem-choice" value="${c.value}"
                aria-pressed="${c.on}"
                @click="${this.onAwakeChoiceClick_}">${c.label}</button>`)}
          <label class="mem-custom">
            <span>Other</span>
            <input class="eg-input mem-number" type="number" id="awake-custom"
                min="${this.capMin_}" max="${this.capMax_}" step="1"
                .value="${this.customCap_ ? String(this.data_.awakeCap) : ''}"
                aria-invalid="${!!this.customCapError_}"
                aria-describedby="awake-help"
                @change="${this.onAwakeCustomChange_}">
          </label>
        </div>
        <span class="mem-help" id="awake-help">
          ${this.customCapError_ ? html`
            <span class="eg-error">${this.customCapError_}</span>` : html`
            Across every profile. The tab you are on always stays awake.`}
        </span>
      </div>

      <div class="mem-field">
        <span class="mem-label-row" id="idle-label">
          Put idle tabs to sleep after
        </span>
        <div class="mem-seg-ctl" role="group" aria-labelledby="idle-label"
            aria-describedby="idle-help">
          ${this.idleChoices_.map((c: MemoryChoice) => html`
            <button class="mem-choice" value="${c.value}"
                aria-pressed="${c.on}"
                @click="${this.onIdleChoiceClick_}">${c.label}</button>`)}
        </div>
        <span class="mem-help" id="idle-help">${this.batteryLine_}</span>
      </div>

      <div class="mem-field">
        <span class="mem-label-row" id="never-label">Never put to sleep</span>
        <ul class="mem-switches" aria-labelledby="never-label">
          <li>
            <button class="mem-switch-row" role="switch" aria-checked="true"
                disabled aria-describedby="never-media-help">
              <span class="mem-switch-text">
                <span>Playing music or video</span>
                <span class="mem-help" id="never-media-help">Always</span>
              </span>
              <span class="mem-switch" aria-hidden="true"></span>
            </button>
          </li>
          <li>
            <button class="mem-switch-row" role="switch" aria-checked="true"
                disabled aria-describedby="never-calls-help">
              <span class="mem-switch-text">
                <span>Calls and screen sharing</span>
                <span class="mem-help" id="never-calls-help">Always</span>
              </span>
              <span class="mem-switch" aria-hidden="true"></span>
            </button>
          </li>
          <li>
            <button class="mem-switch-row" role="switch" aria-checked="true"
                disabled aria-describedby="never-forms-help">
              <span class="mem-switch-text">
                <span>Forms you are typing in</span>
                <span class="mem-help" id="never-forms-help">Always</span>
              </span>
              <span class="mem-switch" aria-hidden="true"></span>
            </button>
          </li>
          <li>
            <button class="mem-switch-row" role="switch" id="never-pinned"
                aria-checked="${this.data_.neverSleepPinned}"
                @click="${this.onPinnedSwitchClick_}">
              <span class="mem-switch-text">
                <span>Pinned tabs</span>
              </span>
              <span class="mem-switch" aria-hidden="true"></span>
            </button>
          </li>
        </ul>
      </div>
    </section>
  </div>

  <section class="eg-panel" aria-labelledby="sleeping-title">
    <h2 class="mem-h2" id="sleeping-title">Sleeping tabs</h2>
    ${this.data_.sleepingTabs.length ? html`
      <ul class="mem-rows">
        ${this.data_.sleepingTabs.map((t: SleepingTab) => html`
          <li class="mem-row eg-sleeping">
            <span class="mem-av mem-av--tab eg-icon" aria-hidden="true"></span>
            <div class="mem-row-main">
              <span>${t.title || t.host}</span>
              <span class="mem-help">${t.host}</span>
            </div>
          </li>`)}
      </ul>` : html`
      <p class="eg-empty">
        No tabs in this profile are asleep. Tabs you have not used for a while
        sleep on their own and wake when you open them.
      </p>`}
  </section>` : ''}
</div>
</eg-page-shell>
<eg-toast></eg-toast>`;
  // clang-format on
}
