// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Purpose: template of <settings-eg-page> (chrome://settings/eg, P2-16): the
// cards of the approved prototype's Settings page (build 6, L17).

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';

import type {EgOption, EgPageLink, EgSegment, SettingsEgPageElement} from './eg_page.js';

// Each <select> row: the label names the control for screen readers. Why
// both ?selected and .value: ?selected sets the first render (the options
// do not exist yet when .value is first set); .value keeps the control in
// step after the user touched it (other windows, a rolled-back save).
// Segments are buttons with aria-pressed in a labelled group.
export function getHtml(this: SettingsEgPageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{egPageTitle}"
    class="cr-centered-card-container">
  <div class="cr-row first">
    <div class="flex cr-padded-text secondary">$i18n{egSettingsIntro}</div>
  </div>
  ${this.pageLinks_.map((link: EgPageLink) => html`
    <cr-link-row class="hr" external
        label="${link.label}" sub-label="${link.subLabel}"
        data-url="${link.url}" @click="${this.onPageLinkClick_}">
    </cr-link-row>
  `)}
</settings-section>

<settings-section page-title="$i18n{egStartupTitle}"
    class="cr-centered-card-container" id="startup">
  ${this.startupLinks_.map((link: EgPageLink, index: number) => html`
    <cr-link-row class="${index === 0 ? 'first' : 'hr'}"
        label="${link.label}" sub-label="${link.subLabel}"
        data-url="${link.url}" @click="${this.onPageLinkClick_}">
    </cr-link-row>
  `)}
</settings-section>

<settings-section page-title="$i18n{egPrivacyTitle}"
    class="cr-centered-card-container" id="privacy">
  ${this.privacyLinks_.map((link: EgPageLink, index: number) => html`
    <cr-link-row class="${index === 0 ? 'first' : 'hr'}"
        label="${link.label}" sub-label="${link.subLabel}"
        data-url="${link.url}" @click="${this.onPageLinkClick_}">
    </cr-link-row>
  `)}
</settings-section>

<settings-section page-title="$i18n{egLookTitle}"
    class="cr-centered-card-container" id="look">
  <cr-link-row class="first" label="${this.verticalTabsLink_.label}"
      sub-label="${this.verticalTabsLink_.subLabel}"
      data-url="${this.verticalTabsLink_.url}"
      @click="${this.onPageLinkClick_}">
  </cr-link-row>
  <div class="cr-row">
    <div class="flex cr-padded-text" aria-hidden="true">
      <div>$i18n{egLookCompact}</div>
      <div class="secondary">$i18n{egLookCompactSub}</div>
    </div>
    <cr-toggle id="compact" aria-label="$i18n{egLookCompact}"
        aria-description="$i18n{egLookCompactSub}"
        .checked="${this.isCompact_()}" ?disabled="${!this.settings_}"
        @change="${this.onCompactChange_}">
    </cr-toggle>
  </div>
  <div class="cr-row">
    <div class="flex cr-padded-text" aria-hidden="true">
      $i18n{egLookMeter}
    </div>
    <cr-toggle id="ramMeter" aria-label="$i18n{egLookMeter}"
        .checked="${this.hasRamMeter_()}" ?disabled="${!this.settings_}"
        @change="${this.onRamMeterChange_}">
    </cr-toggle>
  </div>
</settings-section>

<settings-section page-title="$i18n{egThemeTitle}"
    class="cr-centered-card-container" id="theme">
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
    <div class="cr-row first">
      <div class="flex cr-padded-text">
        <div id="modeLabel">${loadTimeData.getString('egThemeMode')}</div>
        <div class="secondary">$i18n{egThemeSub}</div>
      </div>
      <div class="eg-seg" role="group" aria-labelledby="modeLabel" id="mode">
        ${this.modeSegments_().map((item: EgSegment) => html`
          <button type="button" data-value="${item.value}"
              aria-pressed="${item.pressed}" @click="${this.onModeClick_}">
            ${item.label}
          </button>
        `)}
      </div>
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

<settings-section page-title="$i18n{egSearchTitle}"
    class="cr-centered-card-container" id="search">
  <div class="cr-row first">
    <div class="flex cr-padded-text">
      <div id="engineLabel">$i18n{egSearchLabel}</div>
      <div class="secondary">$i18n{egSearchSub}</div>
    </div>
    <div class="eg-seg" role="group" aria-labelledby="engineLabel"
        id="engine" aria-busy="${!this.searchEngine_}">
      ${this.engineSegments_().map((item: EgSegment) => html`
        <button type="button" data-value="${item.value}"
            aria-pressed="${item.pressed}" ?disabled="${this.isEngineLocked_()}"
            @click="${this.onEngineClick_}">
          ${item.label}
        </button>
      `)}
    </div>
  </div>
  ${this.searchEngine_?.managed ? html`
    <div class="cr-row continuation secondary" id="engineManaged">
      $i18n{egSearchManaged}
    </div>
  ` : ''}
  ${this.searchEngine_ && !this.searchEngine_.managed &&
      this.searchEngine_.id === 'other' ? html`
    <div class="cr-row continuation secondary" id="engineOther">
      $i18n{egSearchOther}
    </div>
  ` : ''}
  <cr-link-row class="hr" label="$i18n{egSearchManage}"
      data-url="${this.searchEnginesUrl_}" @click="${this.onPageLinkClick_}">
  </cr-link-row>
</settings-section>

<settings-section page-title="$i18n{egGoogleTitle}"
    class="cr-centered-card-container" id="google">
  <div class="cr-row first">
    <div class="flex cr-padded-text" aria-hidden="true">
      <div>$i18n{egGoogleToggle}</div>
      <div class="secondary">$i18n{egGoogleToggleSub}</div>
    </div>
    <cr-toggle id="googleAccount" aria-label="$i18n{egGoogleToggle}"
        aria-description="$i18n{egGoogleToggleSub}"
        .checked="${!!this.googleAccount_?.enabled}"
        ?disabled="${!this.googleAccount_}"
        @change="${this.onGoogleAccountChange_}">
    </cr-toggle>
  </div>
</settings-section>

<settings-section page-title="$i18n{egPasswordsTitle}"
    class="cr-centered-card-container" id="passwords">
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
  <cr-link-row class="hr" id="addresses" label="${this.addressesLink_.label}"
      sub-label="${this.addressesLink_.subLabel}"
      data-url="${this.addressesLink_.url}" @click="${this.onPageLinkClick_}">
  </cr-link-row>
</settings-section>

<settings-section page-title="$i18n{egImportTitle}"
    class="cr-centered-card-container" id="import">
  <div class="cr-row first">
    <div class="flex cr-padded-text secondary">$i18n{egImportSub}</div>
    <cr-button id="importButton" data-url="${this.importUrl_}"
        @click="${this.onPageLinkClick_}">
      $i18n{egImportButton}
    </cr-button>
  </div>
</settings-section>

<settings-section page-title="$i18n{egAboutTitle}"
    class="cr-centered-card-container" id="about">
  <div class="cr-row first">
    <div class="flex cr-padded-text eg-about">
      <span class="eg-about-name">$i18n{egAboutTitle}</span>
      <span class="secondary">$i18n{egAboutVersion}</span>
      <span class="secondary">$i18n{egAboutMadeBy}</span>
    </div>
  </div>
</settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
