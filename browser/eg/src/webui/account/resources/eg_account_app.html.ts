// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Template of <eg-account-app>. Every list has loading, empty and error
// states and every control a label (rules W3, W4). Build 6 (L17): the page
// sits in the shared shell (ambient, rail, glass panel; the rail marks
// Profiles, where the account belongs) and uses the prototype's cards: a
// 40 px title, a 16 px lead, cards with 20 px titles and 13 px help, pills.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {SyncServerState} from './eg_account.mojom-webui.js';
import type {EgAccountAppElement} from './eg_account_app.js';
import {MIN_BACKUP_PASSPHRASE, SYNC_TYPES} from './eg_account_strings.js';

// Status lines: errors interrupt (role alert), progress and success don't
// (role status).
export function getHtml(this: EgAccountAppElement) {
  // clang-format off
  return html`
<eg-page-shell current="profiles">
<div class="eg-account eg-stack">
  <header class="eg-account-head">
    <h1>Account and backup</h1>
    <p class="eg-account-lead">Back up every profile: passwords, settings
      and what syncs. Backups are encrypted on this PC before they leave
      it.</p>
  </header>

  ${this.recoveryWords_.length !== 0 ? html`
<section class="eg-panel eg-stack eg-account-section eg-account-wide"
    aria-labelledby="words-title">
  <h2 id="words-title">Your recovery key</h2>
  <p class="eg-account-warning">Write these 24 words down and keep them
    safe. They are shown only once. Without them, a lost passphrase means
    your synced data cannot be recovered.</p>
  <ol class="eg-account-words">
    ${this.recoveryWords_.map((w: string) => html`<li>${w}</li>`)}
  </ol>
  <div class="eg-account-actions">
    <button class="eg-btn eg-btn--primary" type="button"
        @click="${this.onWordsSavedClick_}">I have written them down</button>
  </div>
</section>` : nothing}

  <div class="eg-account-grid">
  <section class="eg-panel eg-stack eg-account-section"
      aria-labelledby="account-title" aria-busy="${this.data_ === null}">
    <div class="eg-account-title">
      <h2 id="account-title">Sync account</h2>
      ${this.data_ !== null ? html`<span class="eg-account-chip"
          data-state="${this.syncChipState_()}">${this.syncChipText_()}</span>`
          : nothing}
    </div>
    ${this.data_ === null ? html`
<p class="eg-loading" role="status">
  Checking the sync server…</p>` : html`${
    this.isState_(SyncServerState.kNotSetUp) ? html`
<h3>Sync server not set up</h3>
<p class="eg-muted">Sync needs an eg-sync server, and none is set up for
  this browser yet. Your passwords and settings stay on this PC. To move them
  to another PC now, use a backup file below.</p>` : html`${
    this.isState_(SyncServerState.kUnreachable) ? html`
<h3>Sync server not reachable</h3>
<p class="eg-muted">${this.data_.serverOrigin} did not answer. Check your
  connection, then try again. Backups below still work.</p>
<div class="eg-account-actions">
  <button class="eg-btn" type="button" @click="${this.onRetryClick_}"
      ?disabled="${this.isBusy_()}"
      aria-busy="${this.busy_ === 'check'}">Try again</button>
</div>` : html`${
    this.data_.signedIn ? html`
<div class="eg-row">
  <p class="eg-account-grow">Signed in as <strong>${this.data_.email}</strong>
    on ${this.data_.serverOrigin}</p>
  <button class="eg-btn" type="button" @click="${this.onLogOutClick_}"
      ?disabled="${this.isBusy_()}"
      aria-busy="${this.busy_ === 'logout'}">Log out</button>
</div>` : html`${
    this.mode_ === 'register' ? html`
<form class="eg-account-form" @submit="${this.onRegisterSubmit_}">
  <h3>Create an account</h3>
  <div class="eg-field">
    <label class="eg-label" for="register-email">Email</label>
    <input class="eg-input" id="register-email" type="email" required
        autocomplete="email">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="register-invite">Invite code</label>
    <input class="eg-input" id="register-invite" required
        autocomplete="off">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="register-passphrase">Passphrase</label>
    <input class="eg-input" id="register-passphrase" type="password" required
        minlength="12" autocomplete="new-password">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="register-confirm">Passphrase again</label>
    <input class="eg-input" id="register-confirm" type="password" required
        minlength="12" autocomplete="new-password">
  </div>
  ${this.accountMessage_ ? html`${this.accountMessage_.isError ? html`
<p class="eg-error" role="alert">${this.accountMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.accountMessage_.text}</p>`}` : nothing}
  <div class="eg-account-actions">
    <button class="eg-btn eg-btn--primary" type="submit"
        ?disabled="${this.isBusy_()}"
        aria-busy="${this.busy_ === 'register'}">Create account</button>
    <button class="eg-btn" type="button" data-mode="login"
        @click="${this.onModeClick_}">
      Back to log in</button>
  </div>
</form>` : html`${
    this.mode_ === 'recover' ? html`
<form class="eg-account-form" @submit="${this.onRecoverSubmit_}">
  <h3>Set a new passphrase with your recovery key</h3>
  <div class="eg-field">
    <label class="eg-label" for="recover-email">Email</label>
    <input class="eg-input" id="recover-email" type="email" required
        autocomplete="email">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="recover-key">Recovery key (24 words)</label>
    <textarea class="eg-input" id="recover-key" required rows="3"
        autocomplete="off" spellcheck="false"></textarea>
  </div>
  <div class="eg-field">
    <label class="eg-label" for="recover-passphrase">New passphrase</label>
    <input class="eg-input" id="recover-passphrase" type="password" required
        minlength="12" autocomplete="new-password">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="recover-confirm">New passphrase again</label>
    <input class="eg-input" id="recover-confirm" type="password" required
        minlength="12" autocomplete="new-password">
  </div>
  <p class="eg-muted">Without the recovery key a lost passphrase means the
    synced data cannot be recovered.</p>
  ${this.accountMessage_ ? html`${this.accountMessage_.isError ? html`
<p class="eg-error" role="alert">${this.accountMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.accountMessage_.text}</p>`}` : nothing}
  <div class="eg-account-actions">
    <button class="eg-btn eg-btn--primary" type="submit"
        ?disabled="${this.isBusy_()}"
        aria-busy="${this.busy_ === 'recover'}">Set new passphrase</button>
    <button class="eg-btn" type="button" data-mode="login"
        @click="${this.onModeClick_}">
      Back to log in</button>
  </div>
</form>` : html`
<form class="eg-account-form" @submit="${this.onLogInSubmit_}">
  <div class="eg-field">
    <label class="eg-label" for="login-email">Email</label>
    <input class="eg-input" id="login-email" type="email" required
        autocomplete="email">
  </div>
  <div class="eg-field">
    <label class="eg-label" for="login-passphrase">Passphrase</label>
    <input class="eg-input" id="login-passphrase" type="password" required
        autocomplete="current-password">
  </div>
  ${this.accountMessage_ ? html`${this.accountMessage_.isError ? html`
<p class="eg-error" role="alert">${this.accountMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.accountMessage_.text}</p>`}` : nothing}
  <div class="eg-account-actions">
    <button class="eg-btn eg-btn--primary" type="submit"
        ?disabled="${this.isBusy_()}"
        aria-busy="${this.busy_ === 'login'}">Log in</button>
    <button class="eg-btn" type="button" data-mode="register"
        @click="${this.onModeClick_}">Create account</button>
    <button class="eg-btn" type="button" data-mode="recover"
        @click="${this.onModeClick_}">Use recovery key</button>
  </div>
</form>`}`}`}`}`}`}
  </section>

  <section class="eg-panel eg-stack eg-account-section"
      aria-labelledby="types-title">
    <h2 id="types-title">What syncs</h2>
    <p class="eg-muted">Saved for this profile now; used once you are
      signed in.</p>
    <fieldset class="eg-stack" ?disabled="${this.data_ === null}">
      <legend class="eg-label">Data types</legend>
      ${SYNC_TYPES.map(t => html`
        <label class="eg-account-check">
          <input type="checkbox" id="type-${t.id}" value="${t.id}"
              .checked="${this.isTypeOn_(t.id)}"
              @change="${this.onTypeChange_}">
          ${t.label}
        </label>`)}
    </fieldset>
    ${this.typesMessage_ ? html`${this.typesMessage_.isError ? html`
<p class="eg-error" role="alert">${this.typesMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.typesMessage_.text}</p>`}` : nothing}
  </section>

  ${this.data_ !== null && this.data_.signedIn &&
      this.isState_(SyncServerState.kReady) ? html`
<section class="eg-panel eg-stack eg-account-section eg-account-wide"
    aria-labelledby="devices-title">
  <h2 id="devices-title">Devices</h2>
  ${this.data_.devices.length === 0 ?
      html`<p class="eg-empty">No devices to show right now.</p>` :
      html`<ul class="eg-list">
    ${this.data_.devices.map(d => html`<li>
      <span class="eg-account-grow">${d.name}
        <span class="eg-muted">${d.platform} · last seen
          ${d.lastSeen.toLocaleString()}${d.current ? ' · this PC' : ''}</span>
      </span>
      ${!d.current ? html`<button class="eg-btn eg-btn--danger"
          type="button" data-device-id="${d.id}" @click="${this.onRevokeClick_}"
          ?disabled="${this.isBusy_()}"
          aria-busy="${this.busy_ === `revoke-${d.id}`}"
          aria-label="Sign out ${d.name}">Sign out</button>` : nothing}
    </li>`)}
  </ul>`}
</section>` : nothing}

  <section class="eg-panel eg-stack eg-account-section eg-account-wide"
      aria-labelledby="backup-title">
    <h2 id="backup-title">Backup file</h2>
    <p class="eg-muted">One encrypted .egbak file with every profile's saved
      passwords and Xenon settings. It works with no account and no
      internet. Windows asks you to confirm it's you before a backup or a
      restore.</p>
    <form class="eg-account-form" @submit="${this.onBackUpSubmit_}">
      <div class="eg-field">
        <label class="eg-label" for="backup-passphrase">Backup
          passphrase</label>
        <input class="eg-input" id="backup-passphrase" type="password"
            required minlength="${MIN_BACKUP_PASSPHRASE}"
            autocomplete="new-password" aria-describedby="backup-hint">
        <span class="eg-muted" id="backup-hint">At least
          ${MIN_BACKUP_PASSPHRASE} characters. Without it the file cannot be
          opened.</span>
      </div>
      <div class="eg-field">
        <label class="eg-label" for="backup-confirm">Passphrase again</label>
        <input class="eg-input" id="backup-confirm" type="password" required
            minlength="${MIN_BACKUP_PASSPHRASE}" autocomplete="new-password">
      </div>
      ${this.backupMessage_ ? html`${this.backupMessage_.isError ? html`
<p class="eg-error" role="alert">${this.backupMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.backupMessage_.text}</p>`}` : nothing}
      <div class="eg-account-actions">
        <button class="eg-btn" type="submit"
            ?disabled="${this.isBusy_()}"
            aria-busy="${this.busy_ === 'backup'}">
          Back up now</button>
      </div>
    </form>

    <form class="eg-account-form" @submit="${this.onRestoreSubmit_}">
      <h3>Restore from a backup</h3>
      <div class="eg-field">
        <label class="eg-label" for="restore-file">Backup file</label>
        <input class="eg-input" id="restore-file" type="file" required
            accept=".egbak">
      </div>
      <div class="eg-field">
        <label class="eg-label" for="restore-passphrase">Backup
          passphrase</label>
        <input class="eg-input" id="restore-passphrase" type="password"
            required autocomplete="off">
      </div>
      <p class="eg-muted">Profiles are matched by their Xenon id; a profile
        that is not on this PC is created. Saved passwords with the same site
        and username are replaced.</p>
      ${this.restoreMessage_ ? html`${this.restoreMessage_.isError ? html`
<p class="eg-error" role="alert">${this.restoreMessage_.text}</p>` : html`
<p class="eg-muted" role="status">${this.restoreMessage_.text}</p>`}` : nothing}
      <div class="eg-account-actions">
        <button class="eg-btn" type="submit" ?disabled="${this.isBusy_()}"
            aria-busy="${this.busy_ === 'restore'}">Restore</button>
      </div>
    </form>
  </section>
  </div>
</div>
</eg-page-shell>`;
  // clang-format on
}
