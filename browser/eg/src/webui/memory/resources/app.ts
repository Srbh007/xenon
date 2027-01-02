// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-memory page (P3-17): memory per profile, sleeping tabs and the
// main action "Free memory now". One GetPageData() on load (rule W2); new
// numbers arrive on OnPageDataChanged, pushed by the browser.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getHtml} from './app.html.js';
import {MemoryBrowserProxy} from './browser_proxy.js';
import type {MemoryPageData, ProfileMemory} from './eg_pages.mojom-webui.js';

export type LoadState = 'loading'|'ready'|'failed';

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
    };
  }

  protected accessor data_: MemoryPageData|null = null;
  protected accessor loadState_: LoadState = 'loading';
  protected accessor freeing_: boolean = false;
  protected accessor status_: string = '';
  private listenerId_: number|null = null;

  // Why light DOM: the shared classes of design/global.css (eg-btn, eg-list,
  // eg-panel ...) must reach the page's markup (rule B7: tokens + global.css
  // only, no page-local colours).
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
  }

  private onData_(data: MemoryPageData) {
    this.data_ = data;
    this.loadState_ = 'ready';
  }

  protected async onFreeMemoryClick_() {
    if (this.freeing_) {
      return;
    }
    this.freeing_ = true;
    this.status_ = '';
    try {
      const {tabsSlept} =
          await MemoryBrowserProxy.getInstance().handler.freeMemoryNow();
      this.status_ = tabsSlept === 0 ?
          'No tabs could sleep right now.' :
          `${tabsSlept} ${tabsSlept === 1 ? 'tab is' : 'tabs are'} now ` +
              'sleeping. New numbers follow in a moment.';
    } catch (e) {
      this.status_ = 'Could not free memory. Try again.';
    } finally {
      this.freeing_ = false;
    }
  }

  // "high" from 80% of the budget, "over" above it (global.css eg-meter).
  protected meterLevel_(): string {
    const data = this.data_;
    if (!data || !data.budgetMb) {
      return '';
    }
    const ratio = data.totalMb / data.budgetMb;
    return ratio > 1 ? 'over' : ratio >= 0.8 ? 'high' : '';
  }

  protected meterScale_(): string {
    const data = this.data_;
    if (!data || !data.budgetMb) {
      return 'scaleX(0)';
    }
    return `scaleX(${Math.min(1, data.totalMb / data.budgetMb)})`;
  }

  protected metricsAvailable_(): boolean {
    return !!this.data_ && this.data_.metricsAvailable;
  }

  protected profileName_(egProfileId: string): string {
    const profile = this.data_?.profiles.find(
        (p: ProfileMemory) => p.egProfileId === egProfileId);
    return profile ? profile.name : '';
  }

  // Why a custom property: the dot colour comes from the profile, and
  // global.css reads it through --eg-profile-color.
  protected dotStyle_(color: string): string {
    return /^#[0-9a-fA-F]{6}$/.test(color) ? `--eg-profile-color: ${color}` :
                                            '';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-memory-app': EgMemoryAppElement;
  }
}

customElements.define(EgMemoryAppElement.is, EgMemoryAppElement);
