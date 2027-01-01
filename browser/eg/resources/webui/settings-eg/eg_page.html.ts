// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Purpose: template of <settings-eg-page> (chrome://settings/eg, P2-16).

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';

import type {EgOption, SelectKey, SettingsEgPageElement} from './eg_page.js';

// One labelled <select> row; the label names the control for screen readers.
// Why both ?selected and .value: ?selected sets the first render (the
// options do not exist yet when .value is first set); .value keeps the
// control in step after the user touched it (other windows, a rolled-back
// save).
function selectRow(
    this: SettingsEgPageElement, key: SelectKey, labelId: string,
    items: EgOption[]) {
  return html`
    <div class="cr-row">
      <div class="flex cr-padded-text" id="${key}Label">
        ${loadTimeData.getString(labelId)}
      </div>
      <select class="md-select" id="${key}" data-key="${key}"
          aria-labelledby="${key}Label"
          .value="${this.settings_ ? String(this.settings_[key]) : ''}"
          @change="${this.onSelectChange_}">
        ${items.map(item => html`
          <option value="${item.value}"
              ?selected="${this.isSelected_(key, item.value)}">
            ${item.label}
          </option>
        `)}
      </select>
    </div>`;
}

export function getHtml(this: SettingsEgPageElement) {
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{egPageTitle}"
    class="cr-centered-card-container">
  ${this.pageLinks_.map((link, index) => html`
    <cr-link-row class="${index === 0 ? 'first' : 'hr'}" external
        label="${link.label}" sub-label="${link.subLabel}"
        data-url="${link.url}" @click="${this.onPageLinkClick_}">
    </cr-link-row>
  `)}
</settings-section>
<settings-section page-title="$i18n{egAppearanceTitle}"
    class="cr-centered-card-container">
  ${this.loadFailed_ ? html`
    <div class="cr-row first" role="alert" id="loadFailed">
      $i18n{egThemeLoadFailed}
    </div>
  ` : ''}
  ${!this.settings_ && !this.loadFailed_ ? html`
    <div class="cr-row first" aria-busy="true" id="loading">
      $i18n{egThemeLoading}
    </div>
  ` : ''}
  ${this.settings_ ? html`
    ${this.saveFailed_ ? html`
      <div class="cr-row first" role="alert" id="saveFailed">
        $i18n{egThemeSaveFailed}
      </div>
    ` : ''}
    ${selectRow.call(this, 'mode', 'egThemeMode', this.modeOptions_)}
    <div class="cr-row">
      <div class="flex cr-padded-text" id="accentLabel">
        $i18n{egThemeAccent}
      </div>
      <input type="color" id="accent" aria-labelledby="accentLabel"
          .value="${this.settings_.accent}" @change="${this.onAccentChange_}">
      <cr-button id="accentReset" @click="${this.onAccentResetClick_}">
        $i18n{egThemeAccentReset}
      </cr-button>
    </div>
    ${selectRow.call(
        this, 'density', 'egThemeDensity', this.densityOptions_)}
    ${selectRow.call(
        this, 'radius', 'egThemeRadius', this.radiusOptions_)}
    ${selectRow.call(
        this, 'fontScale', 'egThemeFontScale',
        this.fontScaleOptions_())}
    <div class="cr-row">
      <div class="flex cr-padded-text" id="toolbarLabel">
        $i18n{egToolbarButtons}
      </div>
    </div>
    <div role="group" aria-labelledby="toolbarLabel" id="toolbar">
      ${this.toolbarOptions_.map(item => html`
        <div class="cr-row continuation">
          <cr-checkbox data-id="${item.value}"
              .checked="${this.hasButton_(item.value)}"
              @change="${this.onToolbarChange_}">
            ${item.label}
          </cr-checkbox>
        </div>
      `)}
    </div>
  ` : ''}
</settings-section>
<settings-section page-title="$i18n{egPasswordsTitle}"
    class="cr-centered-card-container">
  <div class="cr-row first">
    <div class="flex cr-padded-text" aria-hidden="true">
      <div>$i18n{egLeakCheck}</div>
      <div class="secondary">$i18n{egLeakCheckSub}</div>
    </div>
    <cr-toggle id="leakCheck" aria-label="$i18n{egLeakCheck}"
        aria-description="$i18n{egLeakCheckSub}"
        .checked="${!!this.leakCheck_?.enabled}"
        ?disabled="${!this.leakCheck_ || this.leakCheck_.managed}"
        @change="${this.onLeakCheckChange_}">
    </cr-toggle>
  </div>
</settings-section>
<!--_html_template_end_-->`;
}
