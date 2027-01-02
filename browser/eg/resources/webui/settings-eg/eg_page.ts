// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

/**
 * @fileoverview
 * 'settings-eg-page' is chrome://settings/eg (P2-16, build 6 L17): the Xenon
 * section in the cards of the approved prototype's Settings page: links to
 * the EG pages, Start-up, Privacy, Look and feel, Theme (eg.theme.* and
 * eg.toolbar.buttons), Search engine (Google/Bing), Google account
 * (eg.google_account.enabled), Passwords, Bring your Chrome over and About.
 * A change is saved at once and shows at once in every window. Cards that
 * belong to a Chromium page link to it rather than copying its control.
 */
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js';
import 'chrome://resources/cr_elements/cr_link_row/cr_link_row.js';
import 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
import '../settings_page/settings_section.js';

import {getCss as getMdSelectLit} from 'chrome://resources/cr_elements/md_select_lit.css.js';
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {OpenWindowProxyImpl} from 'chrome://resources/js/open_window_proxy.js';
import {css, CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';
import {Router} from '../router.js';
import {getSearchManager} from '../search_settings.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import {getCss as getSettingsSharedLit} from '../settings_shared_lit.css.js';

import type {EgBrowserProxy, GoogleAccountSetting, LeakCheckState, SearchEngineId, SearchEngineState, ThemeSettings} from './eg_browser_proxy.js';
import {EgBrowserProxyImpl, GOOGLE_ACCOUNT_SETTING_CHANGED_EVENT, LEAK_CHECK_CHANGED_EVENT, SEARCH_ENGINE_CHANGED_EVENT, THEME_SETTINGS_CHANGED_EVENT} from './eg_browser_proxy.js';
import {getHtml} from './eg_page.html.js';

export interface EgOption {
  value: string;
  label: string;
}

// One link row: an EG page (architecture section 5.1) or the Chromium page
// a prototype switch belongs to.
export interface EgPageLink {
  url: string;
  label: string;
  subLabel: string;
}

// One pill of a segmented control.
export interface EgSegment {
  value: string;
  label: string;
  pressed: boolean;
}

// The toolbar button the "Memory meter" switch shows or hides.
const RAM_METER_BUTTON = 'ram_meter';

// The toolbar buttons of the checkbox list (architecture section 6.1 order).
// The RAM meter has its own switch in Look and feel (prototype).
const TOOLBAR_BUTTONS: Array<[string, string]> = [
  ['shields', 'egToolbarShields'],
  ['profiles', 'egToolbarProfiles'],
  ['downloads', 'egToolbarDownloads'],
];

// Links of the Start-up, Privacy, Look and feel and Passwords cards:
// [url, string id]; the sub-label is the string id + 'Sub'.
const STARTUP_LINKS: Array<[string, string]> = [
  ['chrome://profile-picker', 'egStartupPicker'],
  ['chrome://settings/onStartup', 'egStartupRestore'],
];
const PRIVACY_LINKS: Array<[string, string]> = [
  ['chrome://settings/security', 'egPrivacyDns'],
  ['chrome://settings/search', 'egPrivacySuggest'],
  ['chrome://settings/content/siteData', 'egPrivacyClearExit'],
];
// Why /contactInfo: Chromium 159 has no /addresses route; its addresses
// live under Autofill, "Contact info" (restored by restore-autofill-settings).
const ADDRESSES_LINK: [string, string] =
    ['chrome://settings/contactInfo', 'egPrivacyAddresses'];
const VERTICAL_TABS_LINK: [string, string] =
    ['chrome://settings/appearance', 'egLookVerticalTabs'];
const SETTINGS_ORIGIN = 'chrome://settings';
const SEARCH_ENGINES_URL = 'chrome://settings/searchEngines';
const IMPORT_URL = 'chrome://eg-welcome';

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

function link([url, id]: [string, string]): EgPageLink {
  return {
    url,
    label: loadTimeData.getString(id),
    subLabel: loadTimeData.getString(`${id}Sub`),
  };
}

// The ThemeSettings keys a <select> can change.
export type SelectKey = 'mode'|'radius'|'fontScale';

const SettingsEgPageElementBase = WebUiListenerMixinLit(CrLitElement);

export class SettingsEgPageElement extends SettingsEgPageElementBase implements
    SettingsPlugin {
  static get is() {
    return 'settings-eg-page';
  }

  static override get styles() {
    // The segmented control of the prototype (.seg): pills in a well. Why
    // the --cr-* fallbacks: chrome://settings loads the --eg-* tokens only
    // through the Xenon restyle (L18); without it the page still reads.
    return [
      getSettingsSharedLit(),
      getMdSelectLit(),
      css`
        .eg-seg {
          display: inline-flex;
          flex-wrap: wrap;
          gap: var(--eg-space-half, 4px);
          padding: var(--eg-space-half, 4px);
          border: 1px solid var(--eg-border, var(--cr-separator-color));
          border-radius: var(--eg-radius-full, 999px);
          background: var(--eg-well, var(--cr-hover-background-color));
        }

        .eg-seg button {
          min-block-size: var(--eg-control-height-sm, 32px);
          min-inline-size: var(--eg-touch-min, 44px);
          padding: 0 var(--eg-space-4, 16px);
          border: 0;
          border-radius: var(--eg-radius-full, 999px);
          background: transparent;
          color: var(--eg-text-muted, var(--cr-secondary-text-color));
          font: inherit;
          font-weight: var(--eg-weight-medium, 500);
          cursor: pointer;
        }

        .eg-seg button[aria-pressed='true'] {
          background: var(--eg-fill-4, var(--cr-active-background-color));
          color: var(--eg-text, var(--cr-primary-text-color));
          box-shadow: var(--eg-shadow-inset, none);
        }

        .eg-seg button:disabled {
          cursor: not-allowed;
          opacity: 0.5;
        }

        .eg-seg button:focus-visible {
          outline: 2px solid var(--eg-focus, var(--cr-focus-outline-color));
          outline-offset: 2px;
        }

        .eg-about {
          display: grid;
          gap: var(--eg-space-1, 4px);
        }

        .eg-about-name {
          font-size: var(--eg-size-3, 20px);
          font-weight: var(--eg-weight-strong, 600);
        }
      `,
    ];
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
      googleAccount_: {type: Object},
      searchEngine_: {type: Object},
    };
  }

  protected accessor settings_: ThemeSettings|null = null;
  protected accessor loadFailed_: boolean = false;
  protected accessor saveFailed_: boolean = false;
  protected accessor leakCheck_: LeakCheckState|null = null;
  protected accessor googleAccount_: GoogleAccountSetting|null = null;
  protected accessor searchEngine_: SearchEngineState|null = null;

  protected readonly pageLinks_: EgPageLink[] = PAGE_LINKS.map(link);
  protected readonly startupLinks_: EgPageLink[] = STARTUP_LINKS.map(link);
  protected readonly privacyLinks_: EgPageLink[] = PRIVACY_LINKS.map(link);
  protected readonly addressesLink_: EgPageLink = link(ADDRESSES_LINK);
  protected readonly verticalTabsLink_: EgPageLink = link(VERTICAL_TABS_LINK);
  protected readonly searchEnginesUrl_: string = SEARCH_ENGINES_URL;
  protected readonly importUrl_: string = IMPORT_URL;
  protected readonly modeOptions_: EgOption[] = options([
    ['system', 'egThemeModeSystem'],
    ['light', 'egThemeModeLight'],
    ['dark', 'egThemeModeDark'],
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
    this.addWebUiListener(
        GOOGLE_ACCOUNT_SETTING_CHANGED_EVENT,
        (setting: GoogleAccountSetting) => {
          this.googleAccount_ = setting;
        });
    this.browserProxy_.getGoogleAccountSetting().then(setting => {
      this.googleAccount_ = setting;
    });
    this.addWebUiListener(
        SEARCH_ENGINE_CHANGED_EVENT, (state: SearchEngineState) => {
          this.searchEngine_ = state;
        });
    this.browserProxy_.getSearchEngine().then(state => {
      this.searchEngine_ = state;
    });
  }

  protected onGoogleAccountChange_(e: CustomEvent<boolean>) {
    this.browserProxy_.setGoogleAccountSetting(e.detail);
  }

  // The Google/Bing pills. Why no pressed pill for 'other': another engine
  // is the default, and pressing one switches to it.
  protected engineSegments_(): EgSegment[] {
    const id = this.searchEngine_?.id;
    return [
      {value: 'google', label: loadTimeData.getString('egSearchGoogle'),
       pressed: id === 'google'},
      {value: 'bing', label: loadTimeData.getString('egSearchBing'),
       pressed: id === 'bing'},
    ];
  }

  protected isEngineLocked_(): boolean {
    return !this.searchEngine_ || !this.searchEngine_.loaded ||
        this.searchEngine_.managed;
  }

  // The "another engine is the default" note: only once the list loaded.
  protected isOtherEngine_(): boolean {
    return !!this.searchEngine_ && this.searchEngine_.loaded &&
        !this.searchEngine_.managed && this.searchEngine_.id === 'other';
  }

  protected onEngineClick_(e: Event) {
    const value = (e.currentTarget as HTMLElement).dataset['value'];
    if ((value === 'google' || value === 'bing') && !this.isEngineLocked_() &&
        this.searchEngine_?.id !== value) {
      const id: SearchEngineId = value;
      this.browserProxy_.setSearchEngine(id);
    }
  }

  // The Light/Dark/Match Windows pills (eg.theme.mode).
  protected modeSegments_(): EgSegment[] {
    return this.modeOptions_.map(item => ({
                                   value: item.value,
                                   label: item.label,
                                   pressed: this.isSelected_('mode', item.value),
                                 }));
  }

  protected onModeClick_(e: Event) {
    const value = (e.currentTarget as HTMLElement).dataset['value'];
    if (!this.settings_ || !value || this.settings_.mode === value) {
      return;
    }
    this.save_({...this.settings_, mode: value});
  }

  // "Compact mode" is eg.theme.density 'compact'.
  protected isCompact_(): boolean {
    return !!this.settings_ && this.settings_.density === 'compact';
  }

  protected onCompactChange_(e: CustomEvent<boolean>) {
    if (!this.settings_) {
      return;
    }
    this.save_(
        {...this.settings_, density: e.detail ? 'compact' : 'comfortable'});
  }

  protected onRamMeterChange_(e: CustomEvent<boolean>) {
    this.setToolbarButton_(RAM_METER_BUTTON, e.detail);
  }

  protected hasRamMeter_(): boolean {
    return this.hasButton_(RAM_METER_BUTTON);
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

  // A chrome://settings link moves inside this tab (the Settings router);
  // any other page opens in a new tab.
  protected onPageLinkClick_(e: Event) {
    const url = (e.currentTarget as HTMLElement).dataset['url'];
    if (!url) {
      return;
    }
    if (url.startsWith(`${SETTINGS_ORIGIN}/`)) {
      const router = Router.getInstance();
      const route = router.getRouteForPath(url.slice(SETTINGS_ORIGIN.length));
      if (route) {
        router.navigateTo(route);
        return;
      }
    }
    OpenWindowProxyImpl.getInstance().openUrl(url);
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
    this.setToolbarButton_(id, e.detail);
  }

  private setToolbarButton_(id: string, shown: boolean) {
    if (!this.settings_) {
      return;
    }
    const buttons = this.settings_.toolbarButtons.filter(b => b !== id);
    if (shown) {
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
