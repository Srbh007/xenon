// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {ProfileInfo} from './eg_pages.mojom-webui.js';
import type {EgProfilesAppElement, GroupChoice, RuleDraft} from
    './eg_profiles_app.js';

export function getHtml(this: EgProfilesAppElement) {
  // clang-format off
  return html`
<eg-page-shell current="profiles" .profileColor="${this.currentColor_()}">
<div class="page">
  <header class="head">
    <div class="intro">
      <h1>Profiles</h1>
      <p class="lead">Each profile keeps its own Gmail, cookies, passwords
        and history. A closed profile uses no memory.</p>
    </div>
    <div class="head-actions">
      <button class="btn" @click="${this.onPickerClick_}">Profile picker</button>
      <button class="btn" ?disabled="${this.saving_}"
          aria-busy="${this.saving_ ? 'true' : 'false'}"
          @click="${this.onNewTemporaryClick_}">New temporary profile</button>
      <button class="btn btn-primary" @click="${this.onNewProfileClick_}">
        <svg class="icon" viewBox="0 0 24 24" aria-hidden="true">
          <path d="M12 5v14M5 12h14"></path></svg>
        New profile
      </button>
    </div>
  </header>

  <div class="filters">
    <div class="search">
      <label class="sr-only" for="search">Search profiles</label>
      <svg class="icon" viewBox="0 0 24 24" aria-hidden="true">
        <path d="M11 19a8 8 0 1 0 0-16 8 8 0 0 0 0 16zM21 21l-4.35-4.35"></path>
      </svg>
      <input id="search" class="input" type="search" .value="${this.query_}"
          placeholder="Search by name or email" @input="${this.onSearchInput_}">
    </div>
    ${this.groupChoices_().length > 1 ? html`
    <div class="seg" role="group" aria-label="Group">
      ${this.groupChoices_().map((c: GroupChoice) => html`
        <button class="${this.isGroupSelected_(c) ? 'on' : ''}"
            data-group="${c.value}"
            aria-pressed="${this.isGroupSelected_(c) ? 'true' : 'false'}"
            @click="${this.onGroupClick_}">${c.label}</button>`)}
    </div>` : ''}
    <span class="count num">${this.countText_()}</span>
    ${this.showOpenAll_() ? html`
    <button class="btn btn-sm" ?disabled="${this.openingAll_}"
        aria-busy="${this.openingAll_ ? 'true' : 'false'}"
        @click="${this.onOpenAllClick_}">Open all of ${this.groupFilter_}</button>` :
      ''}
  </div>

  <section aria-label="Profiles">${this.loadFailed_ ? html`
    <p class="failed" role="alert">
        Could not load your profiles. Reload the page to try again.</p>` : html`${
    this.data_ === null ? html`
    <p class="loading" role="status">Loading profiles&hellip;</p>` : html`${
    this.data_.profiles.length === 0 ? html`
    <p class="empty">No profiles yet.</p>` : html`${
    this.visibleProfiles_().length === 0 ? html`
    <p class="empty" role="status">No profile matches.</p>` : html`
<ul class="cards">
  ${this.visibleProfiles_().map((p: ProfileInfo) => html`
  <li class="card ${p.isCurrent ? 'current' : ''}" style="${this.colorStyle_(p)}">
    <div class="who">
      ${p.avatarDataUrl ? html`
        <img class="av" src="${p.avatarDataUrl}" alt="">` : html`
        <span class="av av-initial" aria-hidden="true">${this.initial_(p)}</span>`}
      <div class="names">
        <span class="name">${p.name}</span>
        <span class="mail ${p.email ? '' : 'none'}">${this.emailText_(p)}</span>
      </div>
      <button class="icon-btn" data-id="${p.egProfileId}"
          data-focus="menu-${p.egProfileId}"
          aria-label="Settings of ${p.name}"
          aria-expanded="${this.isMenuOpen_(p) ? 'true' : 'false'}"
          aria-controls="menu-${p.egProfileId}"
          @click="${this.onMenuClick_}">
        <svg class="icon" viewBox="0 0 24 24" aria-hidden="true">
          <path d="M5 12h.01M12 12h.01M19 12h.01"></path></svg>
      </button>
    </div>
    ${p.isCurrent || p.isTemporary || p.lockWithHello ? html`
    <div class="badges">
      ${p.isCurrent ? html`<span class="chip">This profile</span>` : ''}
      ${p.isTemporary ? html`<span class="chip"
          title="Its data is deleted when its last window closes">Temporary</span>` :
        ''}
      ${p.lockWithHello ? html`<span class="chip">Locked with Windows Hello</span>` :
        ''}
    </div>` : ''}
    <div class="status">
      <i class="state ${p.isOpen ? 'open' : ''}" aria-hidden="true"></i>
      <span class="num">${this.statusText_(p)}</span>
      <span class="spacer"></span>
      ${p.group ? html`<span class="chip">${p.group}</span>` : ''}
    </div>
    <div class="card-actions">
      ${p.isOpen ? html`
      <button class="btn btn-sm" data-id="${p.egProfileId}"
          aria-label="Close every window of ${p.name}"
          @click="${this.onCloseClick_}">Close</button>
      <button class="btn btn-sm" data-id="${p.egProfileId}"
          ?disabled="${p.isCurrent}"
          aria-label="${this.switchLabel_(p)}"
          @click="${this.onOpenClick_}">${p.isCurrent ? 'This window' :
            'Switch'}</button>` : html`
      <button class="btn btn-sm btn-open" data-id="${p.egProfileId}"
          aria-label="Open ${p.name}" @click="${this.onOpenClick_}">Open</button>`}
    </div>
    ${this.isMenuOpen_(p) ? html`
    <div class="menu" id="menu-${p.egProfileId}" role="group"
        aria-label="Settings of ${p.name}" @keydown="${this.onMenuKeydown_}">
      <div class="field">
        <label class="label" for="group-input">Group</label>
        <div class="inline">
          <input id="group-input" class="input" type="text"
              .value="${this.groupDraft_}" maxlength="64"
              placeholder="Business, Personal&hellip;"
              aria-invalid="${this.groupError_ ? 'true' : 'false'}"
              aria-describedby="group-error"
              @input="${this.onGroupInput_}" @keydown="${this.onGroupKeydown_}">
          <button class="btn btn-sm" ?disabled="${this.saving_}"
              aria-busy="${this.saving_ ? 'true' : 'false'}"
              @click="${this.onGroupSaveClick_}">Save group</button>
        </div>
        <span id="group-error" class="error">${this.groupError_}</span>
      </div>
      <label class="check">
        <input type="color" class="swatch" data-id="${p.egProfileId}"
            .value="${this.colorValue_(p)}" ?disabled="${this.saving_}"
            @change="${this.onColorChange_}">
        <span>Colour</span>
      </label>
      <label class="check">
        <input type="checkbox" role="switch" data-id="${p.egProfileId}"
            .checked="${p.openAtStartup}" ?disabled="${this.saving_}"
            @change="${this.onStartupChange_}">
        <span>Open when Xenon starts</span>
      </label>
      <label class="check" title="${p.lockWithHello && !p.isCurrent ?
          'Open this profile to turn its lock off' : ''}">
        <input type="checkbox" role="switch" data-id="${p.egProfileId}"
            .checked="${p.lockWithHello}" ?disabled="${this.lockDisabled_(p)}"
            aria-describedby="lock-note-${p.egProfileId}"
            @change="${this.onLockChange_}">
        <span>Lock with Windows Hello</span>
      </label>
      <span id="lock-note-${p.egProfileId}" class="note">
        ${this.canLock_() ?
          'Asks for Windows Hello before this profile opens. It is a lock, ' +
              'not encryption.' :
          'Set up Windows Hello or a Windows password to lock profiles.'}
      </span>
      <div class="menu-end">
        <button class="btn btn-sm" @click="${this.onMenuDoneClick_}">Done</button>
      </div>
    </div>` : ''}
  </li>`)}
</ul>`}`}`}`}</section>

  ${this.data_ !== null ? html`
  <div class="grid2">
    <section class="panel" aria-labelledby="rules-title">
      <div class="panel-head">
        <h2 id="rules-title">Link rules</h2>
        <button class="btn btn-sm" data-focus="add-rule"
            @click="${this.onAddRuleClick_}"
            ?disabled="${this.rules_.length >= 200}">Add rule</button>
      </div>
      <p class="muted">Links open in the right profile, whichever window you
        click them in. The most specific site wins.</p>
      ${this.rules_.length === 0 ?
        html`<p class="empty">No link rules yet.</p>` :
        html`<ul class="rules">${this.rules_.map((d: RuleDraft, i: number) => html`
<li class="rule">
  <div class="field grow">
    <label class="label" for="pattern-${i}">Site</label>
    <input id="pattern-${i}" class="input mono" type="text" spellcheck="false"
        .value="${d.rule.pattern}" data-index="${i}"
        placeholder="*.example.org"
        aria-invalid="${d.error ? 'true' : 'false'}"
        aria-describedby="pattern-error-${i}"
        @input="${this.onPatternInput_}">
    <span id="pattern-error-${i}" class="error">${d.error}</span>
  </div>
  <div class="field">
    <label class="label" for="profile-${i}">Opens in</label>
    <select id="profile-${i}" class="input" data-index="${i}"
        @change="${this.onRuleProfileChange_}">
      ${this.profiles_().map((p: ProfileInfo) => html`
        <option value="${p.egProfileId}"
            ?selected="${p.egProfileId === d.rule.egProfileId}">${p.name}</option>`)}
      ${!this.profileName_(d.rule.egProfileId) ? html`
        <option value="${d.rule.egProfileId}" selected>Deleted profile</option>` :
        ''}
    </select>
  </div>
  <label class="check">
    <input type="checkbox" .checked="${d.rule.enabled}" data-index="${i}"
        @change="${this.onRuleEnabledChange_}">
    <span>On</span>
  </label>
  <button class="btn btn-sm btn-danger" data-index="${i}"
      aria-label="Remove rule ${d.rule.pattern || i + 1}"
      @click="${this.onRemoveRuleClick_}">Remove</button>
</li>`)}</ul>`}
      <div class="row">
        <span class="spacer"></span>
        <button class="btn btn-sm" ?disabled="${!this.rulesDirty_ || this.saving_}"
            @click="${this.onDiscardRulesClick_}">Discard changes</button>
        <button class="btn btn-sm btn-strong"
            ?disabled="${!this.rulesDirty_ || this.saving_}"
            aria-busy="${this.saving_ ? 'true' : 'false'}"
            @click="${this.onSaveRulesClick_}">Save rules</button>
      </div>
    </section>

    <section class="panel" aria-labelledby="backup-title">
      <div class="panel-head">
        <svg class="icon accent" viewBox="0 0 24 24" aria-hidden="true">
          <path d="M18 10h-1.3A8 8 0 1 0 9 20h9a5 5 0 0 0 0-10z"></path></svg>
        <h2 id="backup-title">Log in once, get everything back</h2>
      </div>
      <p class="lead">Your Xenon account backs up every profile: passwords,
        addresses, bookmarks and settings. It is encrypted on this PC before
        it leaves, so the server can't read it.</p>
      <div class="row">
        <span class="muted">Sign-in and backup state live on the account
          page.</span>
        <span class="spacer"></span>
        <a class="btn btn-sm" href="chrome://eg-account">Open Xenon account</a>
      </div>
    </section>
  </div>` : ''}

  <eg-toast id="toast"></eg-toast>
  <p class="sr-only" role="status" aria-live="polite">${this.status_}</p>
</div>
</eg-page-shell>`;
  // clang-format on
}
