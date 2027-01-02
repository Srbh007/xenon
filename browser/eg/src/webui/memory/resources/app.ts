// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory page (P3-17, build 6 R5/R7): the prototype's MEMORY
// layout inside the shared page shell. Total against the budget, the split
// by profile (the shared processes on their own line, B6-D25), the "How
// sleeping works" settings (budget, awake cap, idle time, pinned tabs) and
// the sleeping tabs. One GetPageData() on load (rule W2); new numbers arrive
// on OnPageDataChanged, pushed by the browser.

import '/eg-shared/rail/eg_page_shell.js';
import '/eg-shared/rail/eg_toast.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getHtml} from './app.html.js';
import {MemoryBrowserProxy} from './browser_proxy.js';
import type {MemoryPageData, ProfileMemory} from './eg_pages.mojom-webui.js';

export type LoadState = 'loading'|'ready'|'failed';

// One part of the segmented bar and its legend entry.
export interface MemorySegment {
  name: string;
  mbLabel: string;
  // --eg-profile-color and --mem-share (0..1 of the bar).
  style: string;
  shared: boolean;
}

// One "By profile" row, computed from ProfileMemory.
export interface MemoryRow {
  id: string;
  name: string;
  initial: string;
  isCurrent: boolean;
  mbLabel: string;
  // --eg-profile-color and --mem-share (0..1 of the largest profile).
  style: string;
  tabsLabel: string;
}

// One choice of a segmented control.
export interface MemoryChoice {
  value: number;
  label: string;
  on: boolean;
}

// The budget slider: 500 MB to 4 GB in 250 MB steps, so the default 750 MB
// is a stop and its label reads exactly "750 MB". The browser accepts 512 to
// 8192 MB, so the lowest stop is sent and shown as BUDGET_FLOOR_MB.
export const BUDGET_MIN_MB = 500;
export const BUDGET_MAX_MB = 4000;
export const BUDGET_STEP_MB = 250;
export const BUDGET_FLOOR_MB = 512;
// eg.memory.awake_cap range (eg_prefs.h kMemoryAwakeCapMin/Max).
export const AWAKE_CAP_MIN = 2;
export const AWAKE_CAP_MAX = 30;
const AWAKE_CHOICES = [4, 6, 8, 12];
const IDLE_CHOICES: Array<[number, string]> =
    [[5, '5 min'], [15, '15 min'], [30, '30 min'], [60, '1 hour']];
// Why 300 ms: dragging the slider sends one write when the hand stops, not
// one per step.
const BUDGET_DEBOUNCE_MS = 300;
const COLOR_RE = /^#[0-9a-fA-F]{6}$/;
const SAVE_FAILED = 'That setting could not be saved. Try again.';

// "750 MB", "1.25 GB", "2 GB".
export function formatMb(mb: number): string {
  if (mb < 1024) {
    return `${mb} MB`;
  }
  return `${Number((mb / 1024).toFixed(2))} GB`;
}

function plural(n: number, one: string, many: string): string {
  return `${n} ${n === 1 ? one : many}`;
}

// Why a custom property: the colour comes from the profile, and global.css
// and app.css read it through --eg-profile-color.
function colorStyle(color: string): string {
  return COLOR_RE.test(color) ? `--eg-profile-color: ${color}; ` : '';
}

function shareStyle(mb: number, den: number): string {
  return `--mem-share: ${Math.min(1, mb / Math.max(1, den)).toFixed(4)}`;
}

function initialOf(name: string): string {
  const first = name.trim().charAt(0);
  return first ? first.toUpperCase() : '?';
}

export class EgMemoryAppElement extends CrLitElement {
  static get is() {
    return 'eg-memory-app';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
      loadState_: {type: String},
      freeing_: {type: Boolean},
      status_: {type: String},
      pendingBudgetMb_: {type: Number},
      customCapError_: {type: String},
      totalLabel_: {type: String},
      budgetLabel_: {type: String},
      stateLine_: {type: String},
      sleepLine_: {type: String},
      sharedLabel_: {type: String},
      barLabel_: {type: String},
      segments_: {type: Array},
      rows_: {type: Array},
      awakeChoices_: {type: Array},
      idleChoices_: {type: Array},
      batteryLine_: {type: String},
      showBudget_: {type: Boolean},
      customCap_: {type: Boolean},
      budgetValue_: {type: Number},
      budgetMinMb_: {type: Number},
      budgetMaxMb_: {type: Number},
      budgetStepMb_: {type: Number},
      capMin_: {type: Number},
      capMax_: {type: Number},
    };
  }

  protected accessor data_: MemoryPageData|null = null;
  protected accessor loadState_: LoadState = 'loading';
  protected accessor freeing_: boolean = false;
  protected accessor status_: string = '';
  // While the slider moves: the value being chosen, shown instead of the
  // stored one until the browser answers.
  protected accessor pendingBudgetMb_: number|null = null;
  protected accessor customCapError_: string = '';

  // Computed in computeLabels_ so the template only reads fields.
  protected accessor totalLabel_: string = '';
  protected accessor budgetLabel_: string = '';
  protected accessor stateLine_: string = '';
  protected accessor sleepLine_: string = '';
  protected accessor sharedLabel_: string = '';
  protected accessor barLabel_: string = '';
  protected accessor segments_: MemorySegment[] = [];
  protected accessor rows_: MemoryRow[] = [];
  protected accessor awakeChoices_: MemoryChoice[] = [];
  protected accessor idleChoices_: MemoryChoice[] = [];
  protected accessor batteryLine_: string = '';
  protected accessor showBudget_: boolean = false;
  protected accessor customCap_: boolean = false;
  protected accessor budgetValue_: number = 0;
  protected accessor budgetMinMb_: number = BUDGET_MIN_MB;
  protected accessor budgetMaxMb_: number = BUDGET_MAX_MB;
  protected accessor budgetStepMb_: number = BUDGET_STEP_MB;
  protected accessor capMin_: number = AWAKE_CAP_MIN;
  protected accessor capMax_: number = AWAKE_CAP_MAX;
  private listenerId_: number|null = null;
  private budgetTimer_: number|null = null;

  // Why light DOM: the shared classes of global.css (eg-btn, eg-list,
  // eg-panel ...) and app.css must reach the page's markup, which is slotted
  // into <eg-page-shell> (rule B7: tokens + global.css only).
  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    const proxy = MemoryBrowserProxy.getInstance();
    this.listenerId_ = proxy.callbackRouter.onPageDataChanged.addListener(
        (data: MemoryPageData) => this.onData_(data));
    proxy.handler.getPageData().then(
        ({data}) => this.onData_(data), () => {
          this.loadState_ = 'failed';
        });
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listenerId_ !== null) {
      MemoryBrowserProxy.getInstance().callbackRouter.removeListener(
          this.listenerId_);
      this.listenerId_ = null;
    }
    if (this.budgetTimer_ !== null) {
      clearTimeout(this.budgetTimer_);
      this.budgetTimer_ = null;
    }
  }

  private onData_(data: MemoryPageData) {
    this.setData_(data);
    this.loadState_ = 'ready';
  }

  // Computes every label, then sets data_ (one render for all of them).
  private setData_(data: MemoryPageData) {
    this.computeLabels_(data);
    this.data_ = data;
  }

  private computeLabels_(data: MemoryPageData) {
    const budgetMb = this.pendingBudgetMb_ ?? data.budgetMb;
    this.budgetValue_ = budgetMb;
    // Why: a stored budget above 4000 MB (import, up to 8 GB) must not be
    // pinned to 4000 MB and overwritten by the first arrow key.
    this.budgetMaxMb_ = Math.max(BUDGET_MAX_MB, budgetMb);
    this.showBudget_ = data.budgetEnabled && budgetMb > 0;
    this.totalLabel_ = formatMb(data.totalMb);
    this.budgetLabel_ = formatMb(budgetMb);
    const ratio = this.showBudget_ ? data.totalMb / budgetMb : 0;
    if (!this.showBudget_) {
      this.stateLine_ = 'No memory budget is set';
    } else if (ratio > 1) {
      this.stateLine_ = 'Over budget, so idle tabs are going to sleep';
    } else if (ratio > 0.9) {
      this.stateLine_ = 'Close to your budget';
    } else {
      this.stateLine_ = 'Within budget';
    }
    const asleep = data.profiles.reduce(
        (sum: number, p: ProfileMemory) => sum + p.sleepingTabCount, 0);
    this.sleepLine_ = `${plural(asleep, 'tab', 'tabs')} asleep, ` +
        `${data.awakeTabCount} of ${data.awakeCap} awake`;
    this.sharedLabel_ = `${data.sharedMb} MB`;

    // Why max(total, budget): under the budget the bar shows the free room;
    // over it, the parts fill the whole bar.
    const den = Math.max(data.totalMb, this.showBudget_ ? budgetMb : 0);
    const segments: MemorySegment[] = [{
      name: 'Shared',
      mbLabel: `${data.sharedMb} MB`,
      style: shareStyle(data.sharedMb, den),
      shared: true,
    }];
    for (const p of data.profiles) {
      if (p.memoryMb > 0) {
        segments.push({
          name: p.name,
          mbLabel: `${p.memoryMb} MB`,
          style: colorStyle(p.color) + shareStyle(p.memoryMb, den),
          shared: false,
        });
      }
    }
    this.segments_ = segments;
    this.barLabel_ = 'Memory by part: ' +
        segments.map((s: MemorySegment) => `${s.name} ${s.mbLabel}`)
            .join(', ');

    const maxMb =
        Math.max(0, ...data.profiles.map((p: ProfileMemory) => p.memoryMb));
    this.rows_ = data.profiles.map((p: ProfileMemory) => {
      const awake = Math.max(0, p.tabCount - p.sleepingTabCount);
      return {
        id: p.egProfileId,
        name: p.name,
        initial: initialOf(p.name),
        isCurrent: p.isCurrent,
        mbLabel: data.metricsAvailable ? `${p.memoryMb} MB` : '',
        style: colorStyle(p.color) + shareStyle(p.memoryMb, maxMb),
        tabsLabel: `${awake} awake, ${p.sleepingTabCount} asleep`,
      };
    });

    this.awakeChoices_ = AWAKE_CHOICES.map(
        (v: number) => ({value: v, label: String(v), on: data.awakeCap === v}));
    this.customCap_ = !AWAKE_CHOICES.includes(data.awakeCap);
    this.idleChoices_ = IDLE_CHOICES.map(
        ([v, label]) => ({value: v, label, on: data.idleSleepMin === v}));
    this.batteryLine_ = `On battery, after ${
        plural(data.batterySleepMin, 'minute', 'minutes')}.`;
  }

  protected async onFreeMemoryClick_() {
    if (this.freeing_) {
      return;
    }
    this.freeing_ = true;
    this.status_ = '';
    let message = '';
    try {
      const {tabsSlept} =
          await MemoryBrowserProxy.getInstance().handler.freeMemoryNow();
      message = tabsSlept === 0 ?
          'No tabs could sleep right now.' :
          `${tabsSlept} ${tabsSlept === 1 ? 'tab is' : 'tabs are'} now ` +
              'asleep. New numbers follow in a moment.';
    } catch (e) {
      message = 'Could not free memory. Try again.';
    } finally {
      this.freeing_ = false;
    }
    this.showToast_(message);
  }

  // Why a fallback: the status line still says it when the toast element is
  // missing (the shared rail pak failed to load).
  private showToast_(message: string) {
    const toast = this.querySelector('eg-toast');
    if (toast) {
      toast.show(message);
    } else {
      this.status_ = message;
    }
  }

  protected onBudgetInput_(e: Event) {
    const raw = Number((e.target as HTMLInputElement).value);
    if (!Number.isFinite(raw)) {
      return;
    }
    const value = Math.max(raw, BUDGET_FLOOR_MB);
    this.pendingBudgetMb_ = value;
    if (this.data_) {
      this.setData_({...this.data_});
    }
    if (this.budgetTimer_ !== null) {
      clearTimeout(this.budgetTimer_);
    }
    this.budgetTimer_ = setTimeout(() => {
      this.budgetTimer_ = null;
      this.commitBudget_(value);
    }, BUDGET_DEBOUNCE_MS);
  }

  private async commitBudget_(mb: number) {
    let ok = false;
    try {
      ({success: ok} =
           await MemoryBrowserProxy.getInstance().handler.setBudgetMb(mb));
    } catch (e) {
      ok = false;
    }
    // Why only when it is still this value: a newer drag keeps its own.
    if (this.pendingBudgetMb_ === mb && this.budgetTimer_ === null) {
      this.pendingBudgetMb_ = null;
      if (this.data_) {
        this.setData_(ok ? {...this.data_, budgetMb: mb} : {...this.data_});
      }
    }
    if (!ok) {
      this.showToast_(SAVE_FAILED);
    }
  }

  protected async onAwakeChoiceClick_(e: Event) {
    const value = Number((e.currentTarget as HTMLButtonElement).value);
    this.customCapError_ = '';
    await this.saveAwakeCap_(value);
  }

  protected async onAwakeCustomChange_(e: Event) {
    const value = Number((e.target as HTMLInputElement).value);
    if (!Number.isInteger(value) || value < AWAKE_CAP_MIN ||
        value > AWAKE_CAP_MAX) {
      this.customCapError_ =
          `Enter a whole number from ${AWAKE_CAP_MIN} to ${AWAKE_CAP_MAX}.`;
      return;
    }
    this.customCapError_ = '';
    await this.saveAwakeCap_(value);
  }

  private async saveAwakeCap_(cap: number) {
    let ok = false;
    try {
      ({success: ok} =
           await MemoryBrowserProxy.getInstance().handler.setAwakeCap(cap));
    } catch (e) {
      ok = false;
    }
    this.applySaved_(ok, {awakeCap: cap});
  }

  protected async onIdleChoiceClick_(e: Event) {
    const value = Number((e.currentTarget as HTMLButtonElement).value);
    let ok = false;
    try {
      ({success: ok} =
           await MemoryBrowserProxy.getInstance().handler.setIdleSleepMin(
               value));
    } catch (e) {
      ok = false;
    }
    this.applySaved_(ok, {idleSleepMin: value});
  }

  protected async onPinnedSwitchClick_() {
    if (!this.data_) {
      return;
    }
    const never = !this.data_.neverSleepPinned;
    let ok = false;
    try {
      ({success: ok} =
           await MemoryBrowserProxy.getInstance().handler.setNeverSleepPinned(
               never));
    } catch (e) {
      ok = false;
    }
    this.applySaved_(ok, {neverSleepPinned: never});
  }

  // Shows a saved value at once; the browser's push follows with the same.
  private applySaved_(ok: boolean, change: Partial<MemoryPageData>) {
    if (ok && this.data_) {
      this.setData_({...this.data_, ...change});
    }
    if (!ok) {
      this.showToast_(SAVE_FAILED);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-memory-app': EgMemoryAppElement;
  }
}

customElements.define(EgMemoryAppElement.is, EgMemoryAppElement);
