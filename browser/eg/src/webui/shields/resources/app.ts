// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields page (P3-17): Shields on or off per site (the main
// action), blocked counts, filter lists and their last update. One
// GetPageData() on load (rule W2); pref changes arrive on OnPageDataChanged.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getHtml} from './app.html.js';
import {ShieldsBrowserProxy} from './browser_proxy.js';
import {ShieldsMode} from './eg_pages.mojom-webui.js';
import type {ShieldsPageData, ShieldsSite} from './eg_pages.mojom-webui.js';

export type LoadState = 'loading'|'ready'|'failed';

export class EgShieldsAppElement extends CrLitElement {
  static get is() {
    return 'eg-shields-app';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
      rows_: {type: Array},
      loadState_: {type: String},
      newSite_: {type: String},
      newSiteError_: {type: String},
      status_: {type: String},
    };
  }

  protected accessor data_: ShieldsPageData|null = null;
  // The site rows shown. Why not data_.sites: a site set back to Standard
  // leaves eg.shields.sites, but its row stays (as Standard) until reload,
  // so the owner can change it again without typing it.
  protected accessor rows_: ShieldsSite[] = [];
  protected accessor loadState_: LoadState = 'loading';
  protected accessor newSite_: string = '';
  protected accessor newSiteError_: string = '';
  protected accessor status_: string = '';
  // The modes a site's select offers, in this order.
  protected readonly modes_: ShieldsMode[] =
      [ShieldsMode.kStandard, ShieldsMode.kStrict, ShieldsMode.kOff];
  private listenerId_: number|null = null;

  // Why light DOM: the shared classes of design/global.css must reach the
  // page's markup (rule B7).
  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    const proxy = ShieldsBrowserProxy.getInstance();
    this.listenerId_ = proxy.callbackRouter.onPageDataChanged.addListener(
        (data: ShieldsPageData) => this.onData_(data));
    proxy.handler.getPageData().then(
        ({data}) => this.onData_(data), () => {
          this.loadState_ = 'failed';
        });
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listenerId_ !== null) {
      ShieldsBrowserProxy.getInstance().callbackRouter.removeListener(
          this.listenerId_);
      this.listenerId_ = null;
    }
  }

  private onData_(data: ShieldsPageData) {
    this.data_ = data;
    this.mergeRows_(data.sites);
    this.loadState_ = 'ready';
  }

  private mergeRows_(sites: ShieldsSite[]) {
    const byOrigin = new Map(sites.map(site => [site.origin, site]));
    const shown = new Set(this.rows_.map(row => row.origin));
    const added = sites.filter(site => !shown.has(site.origin));
    const kept = this.rows_.map(
        row => byOrigin.get(row.origin) ||
            Object.assign({}, row, {mode: ShieldsMode.kStandard}));
    this.rows_ = [...added, ...kept];
  }

  protected onEnabledChange_(e: Event) {
    const enabled = (e.target as HTMLInputElement).checked;
    ShieldsBrowserProxy.getInstance().handler.setShieldsEnabled(enabled);
  }

  // A site's mode select (Standard, Strict, Off); data-origin names the
  // row. On failure the select goes back to the saved mode.
  protected async onSiteModeChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    const origin = select.dataset['origin'] || '';
    const site = this.rows_.find(row => row.origin === origin);
    if (!site) {
      return;
    }
    const mode = Number(select.value) as ShieldsMode;
    if (await this.setMode_(origin, mode)) {
      this.rows_ = this.rows_.map(
          row => row.origin === origin ? Object.assign({}, row, {mode}) : row);
    } else {
      select.value = String(site.mode);
    }
  }

  protected countsAvailable_(): boolean {
    return !!this.data_ && this.data_.countsAvailable;
  }

  protected onNewSiteInput_(e: Event) {
    this.newSite_ = (e.target as HTMLInputElement).value;
    this.newSiteError_ = '';
  }

  // Main action: turn Shields off for a site typed by the owner. A bare host
  // gets https:// in front; the browser checks the origin again.
  protected async onAddSiteSubmit_(e: Event) {
    e.preventDefault();
    const text = this.newSite_.trim();
    if (!text) {
      this.newSiteError_ = 'Type a site, for example electroglobal.in.';
      return;
    }
    const origin = /^https?:\/\//i.test(text) ? text : `https://${text}`;
    if (await this.setMode_(origin, ShieldsMode.kOff)) {
      this.newSite_ = '';
    } else {
      this.newSiteError_ = 'That is not a web address (http or https).';
    }
  }

  private async setMode_(origin: string, mode: ShieldsMode): Promise<boolean> {
    try {
      const {success} =
          await ShieldsBrowserProxy.getInstance().handler.setSiteMode(
              origin, mode);
      this.status_ = success ?
          `Shields for ${origin}: ${this.modeLabel_(mode)}.` :
          'Could not save that site.';
      return success;
    } catch (e) {
      this.status_ = 'Could not save. Try again.';
      return false;
    }
  }

  protected modeLabel_(mode: ShieldsMode): string {
    switch (mode) {
      case ShieldsMode.kStrict:
        return 'Strict';
      case ShieldsMode.kOff:
        return 'Off';
      default:
        return 'Standard';
    }
  }

  protected updateLabel_(hours: number): string {
    if (!hours) {
      return 'Update interval unknown';
    }
    return hours === 1 ? 'Lists update every hour' :
                         `Lists update every ${hours} hours`;
  }

  protected dateLabel_(ms: number): string {
    return ms ? new Date(ms).toLocaleString() : 'Never';
  }

  // The newest list update, as the page's "last update" line.
  protected lastUpdate_(): number {
    const lists = this.data_ ? this.data_.filterLists : [];
    return lists.reduce((newest, l) => Math.max(newest, l.lastUpdatedMs), 0);
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-shields-app': EgShieldsAppElement;
  }
}

customElements.define(EgShieldsAppElement.is, EgShieldsAppElement);
