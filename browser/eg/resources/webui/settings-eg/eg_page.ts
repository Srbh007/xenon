// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/**
 * @fileoverview
 * 'settings-eg-page' is chrome://settings/eg (P2-16): the Xenon section with
 * links to the EG pages, and Appearance (eg.theme.* and eg.toolbar.buttons).
 * A change is saved at once and shows at once in every window.
 */
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js';
import 'chrome://resources/cr_elements/cr_link_row/cr_link_row.js';
import 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
import '../settings_page/settings_section.js';

import {getCss as getMdSelectLit} from 'chrome://resources/cr_elements/md_select_lit.css.js';
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {OpenWindowProxyImpl} from 'chrome://resources/js/open_window_proxy.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';
import {getSearchManager} from '../search_settings.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import {getCss as getSettingsSharedLit} from '../settings_shared_lit.css.js';

import type {EgBrowserProxy, LeakCheckState, ThemeSettings} from './eg_browser_proxy.js';
import {EgBrowserProxyImpl, LEAK_CHECK_CHANGED_EVENT, THEME_SETTINGS_CHANGED_EVENT} from './eg_browser_proxy.js';
import {getHtml} from './eg_page.html.js';

export interface EgOption {
  value: string;
  label: string;
}

// One link row per EG page (architecture section 5.1).
export interface EgPageLink {
  url: string;
  label: string;
  subLabel: string;
}

// The toolbar buttons Xenon ships (architecture section 6.1 default order).
const TOOLBAR_BUTTONS: Array<[string, string]> = [
  ['ram_meter', 'egToolbarRamMeter'],
  ['shields', 'egToolbarShields'],
  ['profiles', 'egToolbarProfiles'],
  ['downloads', 'egToolbarDownloads'],
];

// chrome:// URL and string id of each EG page.
const PAGE_LINKS: Array<[string, string]> = [
  ['chrome://eg-profiles', 'egPagesProfiles'],
  ['chrome://eg-memory', 'egPagesMemory'],
  ['chrome://eg-shields', 'egPagesShields'],
  ['chrome://eg-account', 'egPagesAccount'],
  ['chrome://eg-welcome', 'egPagesWelcome'],
];

function options(pairs: Array<[string, string]>): EgOption[] {
  return pairs.map(([value, id]) => ({value, label: loadTimeData.getString(id)}));
}

// The ThemeSettings keys a <select> can change.
export type SelectKey = 'mode'|'density'|'radius'|'fontScale';

const SettingsEgPageElementBase = WebUiListenerMixinLit(CrLitElement);

export class SettingsEgPageElement extends SettingsEgPageElementBase implements
    SettingsPlugin {
  static get is() {
    return 'settings-eg-page';
  }

  static override get styles() {
    return [getSettingsSharedLit(), getMdSelectLit()];
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      settings_: {type: Object},
      loadFailed_: {type: Boolean},
      saveFailed_: {type: Boolean},
      leakCheck_: {type: Object},
    };
  }

  protected accessor settings_: ThemeSettings|null = null;
  protected accessor loadFailed_: boolean = false;
  protected accessor saveFailed_: boolean = false;
  protected accessor leakCheck_: LeakCheckState|null = null;

  protected readonly pageLinks_: EgPageLink[] = PAGE_LINKS.map(
      ([url, id]) => ({
        url,
        label: loadTimeData.getString(id),
        subLabel: loadTimeData.getString(`${id}Sub`),
      }));
  protected readonly modeOptions_: EgOption[] = options([
    ['system', 'egThemeModeSystem'],
    ['light', 'egThemeModeLight'],
    ['dark', 'egThemeModeDark'],
  ]);
  protected readonly densityOptions_: EgOption[] = options([
    ['comfortable', 'egThemeDensityComfortable'],
    ['compact', 'egThemeDensityCompact'],
  ]);
  protected readonly radiusOptions_: EgOption[] = options([
    ['normal', 'egThemeRadiusNormal'],
    ['sharp', 'egThemeRadiusSharp'],
    ['round', 'egThemeRadiusRound'],
  ]);
  protected readonly toolbarOptions_: EgOption[] = options(TOOLBAR_BUTTONS);

  private browserProxy_: EgBrowserProxy = EgBrowserProxyImpl.getInstance();

  override connectedCallback() {
    super.connectedCallback();
    this.addWebUiListener(
        THEME_SETTINGS_CHANGED_EVENT, (settings: ThemeSettings) => {
          this.settings_ = settings;
        });
    this.browserProxy_.getThemeSettings().then(
        settings => {
          this.settings_ = settings;
          this.loadFailed_ = false;
        },
        () => {
          this.loadFailed_ = true;
        });
    this.addWebUiListener(
        LEAK_CHECK_CHANGED_EVENT, (state: LeakCheckState) => {
          this.leakCheck_ = state;
        });
    this.browserProxy_.getLeakCheck().then(state => {
      this.leakCheck_ = state;
    });
  }

  protected onLeakCheckChange_(e: CustomEvent<boolean>) {
    this.browserProxy_.setLeakCheck(e.detail);
  }

  // Font sizes in steps of 10, plus the stored one if it is between steps.
  protected fontScaleOptions_(): EgOption[] {
    const values = [90, 100, 110, 120, 130];
    const current = this.settings_?.fontScale;
    if (current !== undefined && !values.includes(current)) {
      values.push(current);
      values.sort((a, b) => a - b);
    }
    return values.map(v => ({value: String(v), label: `${v}%`}));
  }

  // The value a <select> row shows ('' while loading).
  protected selectValue_(key: SelectKey): string {
    return this.settings_ ? String(this.settings_[key]) : '';
  }

  protected isSelected_(key: SelectKey, value: string): boolean {
    return !!this.settings_ && String(this.settings_[key]) === value;
  }

  protected hasButton_(id: string): boolean {
    return !!this.settings_ && this.settings_.toolbarButtons.includes(id);
  }

  protected onPageLinkClick_(e: Event) {
    const url = (e.currentTarget as HTMLElement).dataset['url'];
    if (url) {
      OpenWindowProxyImpl.getInstance().openUrl(url);
    }
  }

  protected onSelectChange_(e: Event) {
    const select = e.target as HTMLSelectElement;
    const key = select.dataset['key'] as SelectKey;
    if (!this.settings_) {
      return;
    }
    const next = {...this.settings_};
    if (key === 'fontScale') {
      next.fontScale = Number(select.value);
    } else {
      next[key] = select.value;
    }
    this.save_(next);
  }

  protected onAccentChange_(e: Event) {
    if (!this.settings_) {
      return;
    }
    this.save_(
        {...this.settings_, accent: (e.target as HTMLInputElement).value});
  }

  protected onAccentResetClick_() {
    if (!this.settings_) {
      return;
    }
    this.save_({
      ...this.settings_,
      accent: loadTimeData.getString('egThemeAccentDefault').toLowerCase(),
    });
  }

  // Unchecking removes the button; checking adds it at the end, so the
  // order the user already has is kept.
  protected onToolbarChange_(e: CustomEvent<boolean>) {
    if (!this.settings_) {
      return;
    }
    const id = (e.target as HTMLElement).dataset['id'];
    if (!id) {
      return;
    }
    const buttons = this.settings_.toolbarButtons.filter(b => b !== id);
    if (e.detail) {
      buttons.push(id);
    }
    this.save_({...this.settings_, toolbarButtons: buttons});
  }

  private async save_(next: ThemeSettings) {
    const previous = this.settings_;
    // Why show it before the answer: the native theme redraws at once too,
    // so the page must not lag behind the windows.
    this.settings_ = next;
    let ok = false;
    try {
      ok = await this.browserProxy_.setThemeSettings(next);
    } catch {
      ok = false;
    }
    this.saveFailed_ = !ok;
    if (!ok) {
      this.settings_ = previous;
    }
  }

  // SettingsPlugin implementation
  async searchContents(query: string) {
    const searchRequest = await getSearchManager().search(query, this);
    return searchRequest.getSearchResult();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-eg-page': SettingsEgPageElement;
  }
}

customElements.define(SettingsEgPageElement.is, SettingsEgPageElement);
