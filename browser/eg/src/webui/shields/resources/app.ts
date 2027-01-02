// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// chrome://eg-shields page (P3-17, B6 R6/R7), laid out as the approved
// prototype's SHIELDS screen: week numbers, the defaults for every site,
// the filter lists and the sites with Shields off. One GetPageData() on load
// (rule W2); every change, from any window, arrives on OnPageDataChanged.

import '/eg-shared/rail/eg_page_shell.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {ShieldsBrowserProxy} from './browser_proxy.js';
import {ShieldsMode} from './eg_pages.mojom-webui.js';
import type {FilterListInfo, ShieldsPageData, ShieldsSite} from './eg_pages.mojom-webui.js';

export type LoadState = 'loading'|'ready'|'failed';

// One of the four numbers at the top of the page.
export interface StatCard {
  value: string;
  label: string;
}

// One switch row under "Defaults for every site".
export interface DefaultRow {
  key: DefaultKey;
  label: string;
  help: string;
  on: boolean;
}

export type DefaultKey = 'https'|'cookies'|'banners'|'scripts';

// One switch row under "Filter lists".
export interface ListRow {
  id: string;
  label: string;
  help: string;
  on: boolean;
}

// The easylist-cookie list hides cookie banners (P5-03, F35).
const COOKIE_LIST_ID = 'easylist-cookie';

// Names and purposes of the default lists (eg_prefs.h kDefaultFilterLists).
const LIST_NAMES: Record<string, {name: string, purpose: string}> = {
  'easylist': {name: 'EasyList', purpose: 'Ads'},
  'easyprivacy': {name: 'EasyPrivacy', purpose: 'Trackers'},
  'ublock-filters': {name: 'uBlock filters', purpose: 'Extra fixes'},
  'ublock-unbreak': {name: 'uBlock unbreak', purpose: 'Keeps sites working'},
  'easylist-cookie': {name: 'Cookie notices', purpose: 'Cookie banners'},
};

const DAY_MS = 24 * 60 * 60 * 1000;
const HOUR_MS = 60 * 60 * 1000;
const MINUTE_MS = 60 * 1000;

export class EgShieldsAppElement extends CrLitElement {
  static get is() {
    return 'eg-shields-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
      loadState_: {type: String},
      newSite_: {type: String},
      newSiteError_: {type: String},
      status_: {type: String},
    };
  }

  protected accessor data_: ShieldsPageData|null = null;
  protected accessor loadState_: LoadState = 'loading';
  protected accessor newSite_: string = '';
  protected accessor newSiteError_: string = '';
  protected accessor status_: string = '';
  // True while a change waits for the browser; a second click then waits.
  private busy_: boolean = false;
  private listenerId_: number|null = null;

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
    this.loadState_ = 'ready';
  }

  // ---- Numbers -------------------------------------------------------------

  protected countsAvailable_(): boolean {
    return !!this.data_ && this.data_.countsAvailable;
  }

  // Blocked this week, blocked today, sites with Shields off, lists on. The
  // blocked counts read "–" until the blocker reports (real numbers only).
  protected stats_(): StatCard[] {
    const data = this.data_;
    if (!data) {
      return [];
    }
    const counted = data.countsAvailable;
    const today = data.last7Days[data.last7Days.length - 1] || 0;
    const listsOn = data.filterLists.filter(l => l.enabled).length;
    return [
      {
        value: counted ? this.number_(data.weekTotal) : '–',
        label: 'blocked this week',
      },
      {
        value: counted ? this.number_(today) : '–',
        label: 'blocked today',
      },
      {
        value: this.number_(this.offSites_().length),
        label: 'sites with Shields off',
      },
      {
        value: `${listsOn} of ${data.filterLists.length}`,
        label: 'filter lists on',
      },
    ];
  }

  private number_(n: number): string {
    return n.toLocaleString();
  }

  // ---- Defaults for every site ---------------------------------------------

  protected shieldsOn_(): boolean {
    return !!this.data_ && this.data_.enabled;
  }

  // The level segment: Standard turns Shields on for the profile, Off turns
  // it off (SetShieldsEnabled). Sites keep their own mode either way.
  protected onLevelClick_(e: Event) {
    const button = e.currentTarget as HTMLButtonElement;
    const enabled = button.dataset['level'] === 'standard';
    if (!this.data_ || this.data_.enabled === enabled) {
      return;
    }
    const handler = ShieldsBrowserProxy.getInstance().handler;
    handler.setShieldsEnabled(enabled);
    this.data_ = Object.assign({}, this.data_, {enabled});
    this.status_ = enabled ? 'Shields are on.' :
                             'Shields are off for every site.';
    // Why read back: SetShieldsEnabled has no result, and a managed pref
    // does not change (so no push comes); the page then shows the truth.
    handler.getPageData().then(({data}) => this.onData_(data), () => {});
  }

  protected levelHelp_(): string {
    return this.shieldsOn_() ?
        'Sites listed below keep their own setting' :
        'Shields are off everywhere, including the sites below';
  }

  private cookieList_(): FilterListInfo|undefined {
    return this.data_ ?
        this.data_.filterLists.find(l => l.id === COOKIE_LIST_ID) :
        undefined;
  }

  protected defaultRows_(): DefaultRow[] {
    const data = this.data_;
    if (!data) {
      return [];
    }
    const rows: DefaultRow[] = [
      {
        key: 'https',
        label: 'Upgrade connections to HTTPS',
        help: 'Warns before a site loads without a secure connection',
        on: data.httpsOnly,
      },
      {
        key: 'cookies',
        label: 'Block cross-site cookies',
        help: 'Sites can\u2019t read their cookies on other sites',
        on: data.blockThirdPartyCookies,
      },
    ];
    const cookieList = this.cookieList_();
    if (cookieList) {
      rows.push({
        key: 'banners',
        label: 'Hide cookie banners',
        help: 'Hides cookie notices with the Cookie notices list',
        on: cookieList.enabled,
      });
    }
    rows.push({
      key: 'scripts',
      label: 'Block scripts',
      help: 'Breaks many sites, so it starts off',
      on: data.blockScripts,
    });
    return rows;
  }

  protected async onDefaultToggleClick_(e: Event) {
    const button = e.currentTarget as HTMLButtonElement;
    const key = button.dataset['key'] as DefaultKey;
    const row = this.defaultRows_().find(r => r.key === key);
    if (!row || this.busy_) {
      return;
    }
    const on = !row.on;
    await this.save_(
        this.setDefault_(key, on), `${row.label}: ${on ? 'on' : 'off'}.`);
  }

  private setDefault_(key: DefaultKey, on: boolean):
      Promise<{success: boolean}> {
    const handler = ShieldsBrowserProxy.getInstance().handler;
    switch (key) {
      case 'https':
        return handler.setHttpsOnly(on);
      case 'cookies':
        return handler.setBlockThirdPartyCookies(on);
      case 'banners':
        return handler.setFilterListEnabled(COOKIE_LIST_ID, on);
      case 'scripts':
        return handler.setBlockScripts(on);
    }
  }

  // ---- Filter lists --------------------------------------------------------

  protected listRows_(): ListRow[] {
    if (!this.data_) {
      return [];
    }
    return this.data_.filterLists.map(list => {
      const known = LIST_NAMES[list.id];
      const size = list.sizeKb ? `${this.number_(list.sizeKb)} KB` :
                                 'Not downloaded yet';
      const updated = list.lastUpdatedMs ?
          `Updated ${this.ago_(list.lastUpdatedMs)}` :
          'Never updated';
      return {
        id: list.id,
        label: known ? known.name : list.id,
        help: [known ? known.purpose : '', size, updated]
                  .filter(part => !!part)
                  .join(' \u00b7 '),
        on: list.enabled,
      };
    });
  }

  protected async onListToggleClick_(e: Event) {
    const button = e.currentTarget as HTMLButtonElement;
    const id = button.dataset['id'] || '';
    const list =
        this.data_ ? this.data_.filterLists.find(l => l.id === id) : undefined;
    if (!list || this.busy_) {
      return;
    }
    const on = !list.enabled;
    const known = LIST_NAMES[id];
    await this.save_(
        ShieldsBrowserProxy.getInstance().handler.setFilterListEnabled(id, on),
        `${known ? known.name : id}: ${on ? 'on' : 'off'}.`);
  }

  protected updateLabel_(): string {
    const hours = this.data_ ? this.data_.updateHours : 0;
    if (!hours) {
      return '';
    }
    return hours === 1 ? 'Lists update every hour.' :
                         `Lists update every ${hours} hours.`;
  }

  // ---- Sites ---------------------------------------------------------------

  protected offSites_(): ShieldsSite[] {
    return this.data_ ?
        this.data_.sites.filter(site => site.mode === ShieldsMode.kOff) :
        [];
  }

  protected strictSites_(): ShieldsSite[] {
    return this.data_ ?
        this.data_.sites.filter(site => site.mode === ShieldsMode.kStrict) :
        [];
  }

  protected siteHelp_(site: ShieldsSite): string {
    const parts = [site.mode === ShieldsMode.kStrict ? 'Strict' : 'Off'];
    if (site.updatedAtMs) {
      parts.push(`changed ${this.ago_(site.updatedAtMs)}`);
    }
    if (this.countsAvailable_() && site.blockedCount) {
      parts.push(`${this.number_(site.blockedCount)} blocked`);
    }
    return parts.join(' \u00b7 ');
  }

  // "Turn back on" and "Use standard": the site goes back to Standard.
  protected async onSiteResetClick_(e: Event) {
    const button = e.currentTarget as HTMLButtonElement;
    const origin = button.dataset['origin'] || '';
    if (!origin || this.busy_) {
      return;
    }
    await this.save_(
        ShieldsBrowserProxy.getInstance().handler.setSiteMode(
            origin, ShieldsMode.kStandard),
        `Shields are back on for ${origin}.`, 'Could not change that site.');
  }

  protected onNewSiteInput_(e: Event) {
    this.newSite_ = (e.target as HTMLInputElement).value;
    this.newSiteError_ = '';
  }

  // Turn Shields off for a site typed by the owner. A bare host gets
  // https:// in front; the browser checks the origin again.
  protected async onAddSiteSubmit_(e: Event) {
    e.preventDefault();
    const text = this.newSite_.trim();
    if (!text) {
      this.newSiteError_ = 'Type a site, for example electroglobal.in.';
      return;
    }
    if (this.busy_) {
      return;
    }
    const origin = /^https?:\/\//i.test(text) ? text : `https://${text}`;
    const saved = await this.save_(
        ShieldsBrowserProxy.getInstance().handler.setSiteMode(
            origin, ShieldsMode.kOff),
        `Shields are off for ${origin}.`, 'Could not save that site.');
    if (saved) {
      this.newSite_ = '';
    } else {
      this.newSiteError_ = 'That is not a web address (http or https).';
    }
  }

  // ---- Shared --------------------------------------------------------------

  // Waits for one change. The new values arrive on OnPageDataChanged, so
  // nothing is changed here but the status line.
  private async save_(
      request: Promise<{success: boolean}>, done: string,
      failed: string = 'Could not change that. Your organization may manage it.'):
      Promise<boolean> {
    this.busy_ = true;
    try {
      const {success} = await request;
      this.status_ = success ? done : failed;
      return success;
    } catch (e) {
      this.status_ = 'Could not save. Try again.';
      return false;
    } finally {
      this.busy_ = false;
    }
  }

  // "2 hours ago", "yesterday", "3 days ago".
  private ago_(ms: number): string {
    const format = new Intl.RelativeTimeFormat(undefined, {numeric: 'auto'});
    const diff = ms - Date.now();
    if (Math.abs(diff) < HOUR_MS) {
      return format.format(Math.round(diff / MINUTE_MS), 'minute');
    }
    if (Math.abs(diff) < DAY_MS) {
      return format.format(Math.round(diff / HOUR_MS), 'hour');
    }
    return format.format(Math.round(diff / DAY_MS), 'day');
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-shields-app': EgShieldsAppElement;
  }
}

customElements.define(EgShieldsAppElement.is, EgShieldsAppElement);
