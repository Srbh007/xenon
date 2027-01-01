// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {ProfileInfo} from './eg_pages.mojom-webui.js';
import type {EgProfilesAppElement, ProfileGroup, RuleDraft} from './eg_profiles_app.js';

function profileRow(this: EgProfilesAppElement, p: ProfileInfo) {
  const editing = this.editingId_ === p.egProfileId;
  // clang-format off
  return html`
<tr>
  <th scope="row">
    <span class="name">
      <span class="dot" style="${this.dotStyle_(p)}" aria-hidden="true"></span>
      <span>${p.name}</span>
      ${p.isCurrent ? html`<span class="badge">This profile</span>` : nothing}
      ${p.isTemporary ? html`<span class="badge"
          title="Its data is deleted when its last window closes">Temporary</span>` :
        nothing}
    </span>
  </th>
  <td>
    ${editing ? html`
      <label class="sr-only" for="group-input">Group for ${p.name}</label>
      <input id="group-input" class="input" type="text"
          .value="${this.groupDraft_}" maxlength="64"
          aria-invalid="${this.groupError_ ? 'true' : 'false'}"
          aria-describedby="group-error"
          @input="${this.onGroupInput_}" @keydown="${this.onGroupKeydown_}">
      <span id="group-error" class="error">${this.groupError_}</span>` :
      html`${p.group || html`<span class="muted">No group</span>`}`}
  </td>
  <td>
    <label class="check" title="${p.lockWithHello && !p.isCurrent ?
        'Open this profile to turn its lock off' : ''}">
      <input type="checkbox" role="switch" data-id="${p.egProfileId}"
          .checked="${p.lockWithHello}" ?disabled="${this.lockDisabled_(p)}"
          aria-label="Lock ${p.name} with Windows Hello"
          aria-describedby="lock-note-${p.egProfileId}"
          @change="${this.onLockChange_}">
      <span aria-hidden="true">${p.lockWithHello ? 'On' : 'Off'}</span>
    </label>
    <span id="lock-note-${p.egProfileId}" class="note">
      ${this.data_?.canLock ?
        'Asks for Windows Hello before this profile opens. It is a lock, ' +
            'not encryption.' :
        'Set up Windows Hello or a Windows password to lock profiles'}
    </span>
  </td>
  <td>
    <span class="muted" title="Per-profile memory use arrives with the RAM meter">
      <span aria-hidden="true">&ndash;</span><span class="sr-only">Not measured yet</span>
    </span>
  </td>
  <td class="actions">
    ${editing ? html`
      <button class="btn btn-primary" ?disabled="${this.saving_}"
          aria-busy="${this.saving_ ? 'true' : 'false'}"
          @click="${this.onGroupSaveClick_}">Save</button>
      <button class="btn" @click="${this.onGroupCancelClick_}">Cancel</button>` :
      html`
      <button class="btn" data-id="${p.egProfileId}"
          data-focus="edit-${p.egProfileId}"
          aria-label="Edit group of ${p.name}"
          @click="${this.onEditGroupClick_}">Edit group</button>
      <button class="btn btn-primary" data-id="${p.egProfileId}"
          aria-label="Open ${p.name}" @click="${this.onOpenClick_}">Open</button>`}
  </td>
</tr>`;
  // clang-format on
}

function profileList(this: EgProfilesAppElement) {
  if (this.loadFailed_) {
    return html`<p class="failed" role="alert">
        Could not load your profiles. Reload the page to try again.</p>`;
  }
  if (this.data_ === null) {
    return html`<p class="loading" role="status">Loading profiles&hellip;</p>`;
  }
  if (this.data_.profiles.length === 0) {
    return html`<p class="empty">No profiles yet.</p>`;
  }
  const groups: ProfileGroup[] = this.visibleGroups_();
  if (groups.length === 0) {
    return html`<p class="empty" role="status">No profile matches.</p>`;
  }
  // clang-format off
  return html`
<table class="table">
  <caption class="sr-only">Profiles by group</caption>
  <thead>
    <tr>
      <th scope="col">Profile</th>
      <th scope="col">Group</th>
      <th scope="col">Windows Hello lock</th>
      <th scope="col">RAM</th>
      <th scope="col"><span class="sr-only">Actions</span></th>
    </tr>
  </thead>
  ${groups.map(g => html`
  <tbody>
    <tr class="group-row">
      <th scope="rowgroup" colspan="5">
        ${g.name || 'No group'}
        <span class="muted">(${g.profiles.length})</span>
      </th>
    </tr>
    ${g.profiles.map(p => profileRow.call(this, p))}
  </tbody>`)}
</table>`;
  // clang-format on
}

function ruleRow(this: EgProfilesAppElement, d: RuleDraft, i: number) {
  // clang-format off
  return html`
<li class="rule">
  <div class="field">
    <label class="label" for="pattern-${i}">Site</label>
    <input id="pattern-${i}" class="input" type="text" spellcheck="false"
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
      ${this.data_!.profiles.map(p => html`
        <option value="${p.egProfileId}"
            ?selected="${p.egProfileId === d.rule.egProfileId}">${p.name}</option>`)}
      ${this.profileName_(d.rule.egProfileId) ? nothing : html`
        <option value="${d.rule.egProfileId}" selected>Deleted profile</option>`}
    </select>
  </div>
  <label class="check">
    <input type="checkbox" .checked="${d.rule.enabled}" data-index="${i}"
        @change="${this.onRuleEnabledChange_}">
    <span>On</span>
  </label>
  <button class="btn btn-danger" data-index="${i}"
      aria-label="Remove rule ${d.rule.pattern || i + 1}"
      @click="${this.onRemoveRuleClick_}">Remove</button>
</li>`;
  // clang-format on
}

function ruleEditor(this: EgProfilesAppElement) {
  if (this.data_ === null) {
    return nothing;
  }
  // clang-format off
  return html`
<section class="panel" aria-labelledby="rules-title">
  <h2 id="rules-title">Link rules</h2>
  <p class="muted">A link from another app to a matching site opens in the
    chosen profile. The most specific site wins.</p>
  ${this.rules_.length === 0 ?
    html`<p class="empty">No link rules yet.</p>` :
    html`<ul class="rules">${this.rules_.map((d, i) => ruleRow.call(this, d, i))}</ul>`}
  <div class="row">
    <button class="btn" data-focus="add-rule" @click="${this.onAddRuleClick_}"
        ?disabled="${this.rules_.length >= 200}">Add rule</button>
    <span class="spacer"></span>
    <button class="btn" ?disabled="${!this.rulesDirty_ || this.saving_}"
        @click="${this.onDiscardRulesClick_}">Discard changes</button>
    <button class="btn btn-primary"
        ?disabled="${!this.rulesDirty_ || this.saving_}"
        aria-busy="${this.saving_ ? 'true' : 'false'}"
        @click="${this.onSaveRulesClick_}">Save rules</button>
  </div>
</section>`;
  // clang-format on
}

export function getHtml(this: EgProfilesAppElement) {
  // clang-format off
  return html`
<main class="page">
  <h1>Profiles</h1>
  <div class="row toolbar">
    <div class="field grow">
      <label class="label" for="search">Search profiles</label>
      <input id="search" class="input" type="search" .value="${this.query_}"
          placeholder="Name or group" @input="${this.onSearchInput_}">
    </div>
    <div class="field">
      <label class="label" for="group-filter">Group</label>
      <select id="group-filter" class="input"
          @change="${this.onGroupFilterChange_}">
        <option value="*" ?selected="${this.groupFilter_ === '*'}">All groups</option>
        ${this.groupNames_().map(name => html`
          <option value="${name}" ?selected="${this.groupFilter_ === name}">${name}</option>`)}
        <option value="" ?selected="${this.groupFilter_ === ''}">No group</option>
      </select>
    </div>
    <button class="btn" ?disabled="${this.saving_}"
        aria-busy="${this.saving_ ? 'true' : 'false'}"
        @click="${this.onNewTemporaryClick_}">New temporary profile</button>
  </div>
  <section class="panel" aria-label="Profiles">${profileList.call(this)}</section>
  ${ruleEditor.call(this)}
  <p class="sr-only" role="status" aria-live="polite">${this.status_}</p>
</main>`;
  // clang-format on
}
