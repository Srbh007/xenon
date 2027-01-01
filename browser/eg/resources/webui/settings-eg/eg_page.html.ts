// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Purpose: template of <settings-eg-page> (chrome://settings/eg, P2-16).

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';

import type {EgOption, EgPageLink, SettingsEgPageElement} from './eg_page.js';

// Each <select> row: the label names the control for screen readers. Why
// both ?selected and .value: ?selected sets the first render (the options
// do not exist yet when .value is first set); .value keeps the control in
// step after the user touched it (other windows, a rolled-back save).
export function getHtml(this: SettingsEgPageElement) {
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{egPageTitle}"
    class="cr-centered-card-container">
  ${this.pageLinks_.map((link: EgPageLink, index: number) => html`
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
    <div class="cr-row">
      <div class="flex cr-padded-text" id="modeLabel">
        ${loadTimeData.getString('egThemeMode')}
      </div>
      <select class="md-select" id="mode" data-key="mode"
          aria-labelledby="modeLabel"
          .value="${this.selectValue_('mode')}"
          @change="${this.onSelectChange_}">
        ${this.modeOptions_.map((item: EgOption) => html`
          <option value="${item.value}"
              ?selected="${this.isSelected_('mode', item.value)}">
            ${item.label}
          </option>
        `)}
      </select>
    </div>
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
    <div class="cr-row">
      <div class="flex cr-padded-text" id="densityLabel">
        ${loadTimeData.getString('egThemeDensity')}
      </div>
      <select class="md-select" id="density" data-key="density"
          aria-labelledby="densityLabel"
          .value="${this.selectValue_('density')}"
          @change="${this.onSelectChange_}">
        ${this.densityOptions_.map((item: EgOption) => html`
          <option value="${item.value}"
              ?selected="${this.isSelected_('density', item.value)}">
            ${item.label}
          </option>
        `)}
      </select>
    </div>
    <div class="cr-row">
      <div class="flex cr-padded-text" id="radiusLabel">
        ${loadTimeData.getString('egThemeRadius')}
      </div>
      <select class="md-select" id="radius" data-key="radius"
          aria-labelledby="radiusLabel"
          .value="${this.selectValue_('radius')}"
          @change="${this.onSelectChange_}">
        ${this.radiusOptions_.map((item: EgOption) => html`
          <option value="${item.value}"
              ?selected="${this.isSelected_('radius', item.value)}">
            ${item.label}
          </option>
        `)}
      </select>
    </div>
    <div class="cr-row">
      <div class="flex cr-padded-text" id="fontScaleLabel">
        ${loadTimeData.getString('egThemeFontScale')}
      </div>
      <select class="md-select" id="fontScale" data-key="fontScale"
          aria-labelledby="fontScaleLabel"
          .value="${this.selectValue_('fontScale')}"
          @change="${this.onSelectChange_}">
        ${this.fontScaleOptions_().map((item: EgOption) => html`
          <option value="${item.value}"
              ?selected="${this.isSelected_('fontScale', item.value)}">
            ${item.label}
          </option>
        `)}
      </select>
    </div>
    <div class="cr-row">
      <div class="flex cr-padded-text" id="toolbarLabel">
        $i18n{egToolbarButtons}
      </div>
    </div>
    <div role="group" aria-labelledby="toolbarLabel" id="toolbar">
      ${this.toolbarOptions_.map((item: EgOption) => html`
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
