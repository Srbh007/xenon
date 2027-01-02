// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Purpose: the page side of eg::SettingsEgHandler (chrome://settings/eg,
// P2-16). Carries the eg.mojom.SettingsEgHandler methods over chrome.send.

import {sendWithPromise} from 'chrome://resources/js/cr.js';

// ThemeSettings (architecture section 4.1). Keys match eg_theme_settings.h.
export interface ThemeSettings {
  // 'system', 'light' or 'dark'.
  mode: string;
  // '#rrggbb'.
  accent: string;
  // 'comfortable' or 'compact'.
  density: string;
  // 'normal', 'sharp' or 'round'.
  radius: string;
  // Percent, 90 to 130.
  fontScale: number;
  // Toolbar button ids, in order.
  toolbarButtons: string[];
}

// Fired with a ThemeSettings whenever a theme pref changes anywhere.
export const THEME_SETTINGS_CHANGED_EVENT = 'eg-theme-settings-changed';

// The leaked-password warning (password_manager kPasswordLeakDetectionEnabled).
export interface LeakCheckState {
  enabled: boolean;
  // Set by policy: shown locked.
  managed: boolean;
}

// Fired with a LeakCheckState whenever the pref changes.
export const LEAK_CHECK_CHANGED_EVENT = 'eg-leak-check-changed';

// "Use my Google account name and photo" (eg.google_account.enabled).
export interface GoogleAccountSetting {
  enabled: boolean;
  // Set by policy: shown locked.
  managed: boolean;
}

// Fired with a GoogleAccountSetting whenever the pref changes.
export const GOOGLE_ACCOUNT_SETTING_CHANGED_EVENT =
    'googleAccountSettingChanged';

// The profile's default search engine. id is 'other' while the engine list
// loads and for any engine but Google and Bing.
export type SearchEngineId = 'google'|'bing'|'other';

export interface SearchEngineState {
  id: SearchEngineId;
  // Set by policy or an extension: shown locked.
  managed: boolean;
  // False until the engine list has loaded (id is 'other' then).
  loaded: boolean;
}

// Fired with a SearchEngineState whenever the engine list changes.
export const SEARCH_ENGINE_CHANGED_EVENT = 'eg-search-engine-changed';

export interface EgBrowserProxy {
  // The one call on load (rule W2).
  getThemeSettings(): Promise<ThemeSettings>;
  // Saves and applies at once. False: out of range, nothing saved.
  setThemeSettings(settings: ThemeSettings): Promise<boolean>;
  getLeakCheck(): Promise<LeakCheckState>;
  setLeakCheck(enabled: boolean): void;
  getGoogleAccountSetting(): Promise<GoogleAccountSetting>;
  setGoogleAccountSetting(enabled: boolean): void;
  getSearchEngine(): Promise<SearchEngineState>;
  // 'google' or 'bing'; the answer comes as SEARCH_ENGINE_CHANGED_EVENT.
  setSearchEngine(id: SearchEngineId): void;
}

export class EgBrowserProxyImpl implements EgBrowserProxy {
  getThemeSettings() {
    return sendWithPromise<ThemeSettings>('egGetThemeSettings');
  }

  setThemeSettings(settings: ThemeSettings) {
    return sendWithPromise<boolean>('egSetThemeSettings', settings);
  }

  getLeakCheck() {
    return sendWithPromise<LeakCheckState>('egGetLeakCheck');
  }

  setLeakCheck(enabled: boolean) {
    chrome.send('egSetLeakCheck', [enabled]);
  }

  getGoogleAccountSetting() {
    return sendWithPromise<GoogleAccountSetting>('getGoogleAccountSetting');
  }

  setGoogleAccountSetting(enabled: boolean) {
    chrome.send('setGoogleAccountSetting', [enabled]);
  }

  getSearchEngine() {
    return sendWithPromise<SearchEngineState>('egGetSearchEngine');
  }

  setSearchEngine(id: SearchEngineId) {
    chrome.send('egSetSearchEngine', [id]);
  }

  static getInstance(): EgBrowserProxy {
    return instance || (instance = new EgBrowserProxyImpl());
  }

  static setInstance(obj: EgBrowserProxy) {
    instance = obj;
  }
}

let instance: EgBrowserProxy|null = null;
