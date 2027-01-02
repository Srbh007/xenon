// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-account-app>: the root of chrome://eg-account (P4-14, P4-15). Makes
// the one GetPageData() call on load, then follows OnPageDataChanged (rule
// W2). Renders into the document, not a shadow root, so the shared classes
// of eg-shared/global.css apply (rule B7). Build 6: wrapped in the shared
// <eg-page-shell current="profiles"> (B6-D15; eg-account is not in the rail,
// its content belongs to Profiles).

import '/eg-shared/rail/eg_page_shell.js';

import {assert} from '//resources/js/assert.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';
import type {BigBuffer} from '//resources/mojo/mojo/public/mojom/base/big_buffer.mojom-webui.js';

import {AccountBrowserProxy} from './browser_proxy.js';
import {AccountResult, BackupResult, SyncServerState} from './eg_account.mojom-webui.js';
import type {AccountPageData} from './eg_account.mojom-webui.js';
import {getHtml} from './eg_account_app.html.js';
import {accountResultText, backupResultText, MAX_BACKUP_BYTES, MIN_BACKUP_PASSPHRASE, SYNC_TYPES} from './eg_account_strings.js';
import type {AccountMode, StatusMessage} from './eg_account_strings.js';

// The bytes of a BigBuffer: small ones come inline, large ones (the usual
// case for a backup) as a shared memory region.
function bytesOf(buffer: BigBuffer): Uint8Array<ArrayBuffer> {
  if (Array.isArray(buffer.bytes)) {
    return new Uint8Array(buffer.bytes);
  }
  assert(!!buffer.sharedMemory, 'BigBuffer holds no data');
  const region = buffer.sharedMemory;
  const {buffer: mapped, result} =
      region.bufferHandle.mapBuffer(0, region.size);
  assert(result === Mojo.RESULT_OK, 'Could not map the backup file');
  return new Uint8Array(mapped);
}

export class EgAccountAppElement extends CrLitElement {
  static get is() {
    return 'eg-account-app';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
      mode_: {type: String},
      busy_: {type: String},
      accountMessage_: {type: Object},
      recoveryWords_: {type: Array},
      backupMessage_: {type: Object},
      restoreMessage_: {type: Object},
      typesMessage_: {type: Object},
    };
  }

  // Why null: null is the loading state (rule W3).
  protected accessor data_: AccountPageData|null = null;
  protected accessor mode_: AccountMode = 'login';
  // The action running now ('login', 'backup', ...), or '' when idle.
  protected accessor busy_: string = '';
  protected accessor accountMessage_: StatusMessage|null = null;
  // Shown once, right after sign-up, until the user confirms.
  protected accessor recoveryWords_: string[] = [];
  protected accessor backupMessage_: StatusMessage|null = null;
  protected accessor restoreMessage_: StatusMessage|null = null;
  protected accessor typesMessage_: StatusMessage|null = null;

  private proxy_: AccountBrowserProxy = AccountBrowserProxy.getInstance();
  private listenerId_: number|null = null;

  // Why no shadow root: global.css (eg-page, eg-panel, eg-btn ...) must
  // reach the page's elements.
  protected override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    this.listenerId_ = this.proxy_.callbackRouter.onPageDataChanged.addListener(
        (data: AccountPageData) => {
          this.data_ = data;
        });
    this.proxy_.handler.getPageData().then(({data}) => {
      this.data_ = data;
    });
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listenerId_ !== null) {
      this.proxy_.callbackRouter.removeListener(this.listenerId_);
      this.listenerId_ = null;
    }
  }

  protected isState_(state: SyncServerState): boolean {
    return this.data_ !== null && this.data_.serverState === state;
  }

  // The pill next to "Sync account": 'ok' (signed in), 'warn' (server not
  // set up or not reachable) or 'off' (signed out).
  protected syncChipState_(): string {
    if (this.isState_(SyncServerState.kNotSetUp) ||
        this.isState_(SyncServerState.kUnreachable)) {
      return 'warn';
    }
    return this.data_ !== null && this.data_.signedIn ? 'ok' : 'off';
  }

  protected syncChipText_(): string {
    if (this.isState_(SyncServerState.kNotSetUp)) {
      return 'Not set up';
    }
    if (this.isState_(SyncServerState.kUnreachable)) {
      return 'Not reachable';
    }
    return this.data_ !== null && this.data_.signedIn ? 'Signed in' :
                                                        'Signed out';
  }

  protected isTypeOn_(id: string): boolean {
    return this.data_ !== null && this.data_.enabledTypes.includes(id);
  }

  // Reads and clears a form field (passphrases never stay in the DOM).
  private take_(id: string, clear: boolean): string {
    const input = this.querySelector<HTMLInputElement>(`#${id}`);
    if (!input) {
      return '';
    }
    const value = input.value;
    if (clear) {
      input.value = '';
    }
    return value;
  }

  protected isBusy_(): boolean {
    return this.busy_ !== '';
  }

  // The "Create account", "Use recovery key" and "Back to log in" buttons;
  // data-mode names the form to show.
  protected onModeClick_(e: Event) {
    const mode = (e.currentTarget as HTMLElement).dataset['mode'];
    if (mode === 'login' || mode === 'register' || mode === 'recover') {
      this.mode_ = mode;
      this.accountMessage_ = null;
    }
  }

  protected async onRetryClick_() {
    this.busy_ = 'check';
    await this.proxy_.handler.checkServer();
    const {data} = await this.proxy_.handler.getPageData();
    this.data_ = data;
    this.busy_ = '';
  }

  protected async onLogInSubmit_(e: Event) {
    e.preventDefault();
    const email = this.take_('login-email', false).trim();
    const passphrase = this.take_('login-passphrase', true);
    this.busy_ = 'login';
    const {result} = await this.proxy_.handler.logIn(email, passphrase);
    this.busy_ = '';
    this.accountMessage_ = result === AccountResult.kOk ?
        null :
        {text: accountResultText(result), isError: true};
  }

  protected async onRegisterSubmit_(e: Event) {
    e.preventDefault();
    const email = this.take_('register-email', false).trim();
    const invite = this.take_('register-invite', false).trim();
    const passphrase = this.take_('register-passphrase', true);
    const confirm = this.take_('register-confirm', true);
    if (passphrase !== confirm) {
      this.accountMessage_ = {text: 'The passphrases do not match.', isError: true};
      return;
    }
    this.busy_ = 'register';
    const {result, recoveryWords} =
        await this.proxy_.handler.register(email, invite, passphrase);
    this.busy_ = '';
    if (result === AccountResult.kOk) {
      this.recoveryWords_ = recoveryWords;
      this.accountMessage_ = null;
      return;
    }
    this.accountMessage_ = {text: accountResultText(result), isError: true};
  }

  protected onWordsSavedClick_() {
    this.recoveryWords_ = [];
  }

  protected async onRecoverSubmit_(e: Event) {
    e.preventDefault();
    const email = this.take_('recover-email', false).trim();
    const key = this.take_('recover-key', true).trim().replace(/\s+/g, ' ');
    const passphrase = this.take_('recover-passphrase', true);
    const confirm = this.take_('recover-confirm', true);
    if (passphrase !== confirm) {
      this.accountMessage_ = {text: 'The passphrases do not match.', isError: true};
      return;
    }
    this.busy_ = 'recover';
    const {result} =
        await this.proxy_.handler.recover(email, key, passphrase);
    this.busy_ = '';
    this.accountMessage_ = result === AccountResult.kOk ?
        {text: 'Your new passphrase is set, and you are signed in.', isError: false} :
        {text: accountResultText(result), isError: true};
  }

  protected async onLogOutClick_() {
    this.busy_ = 'logout';
    await this.proxy_.handler.logOut();
    this.busy_ = '';
  }

  protected async onTypeChange_(e: Event) {
    const changed = e.target as HTMLInputElement;
    const types = SYNC_TYPES.map(t => t.id).filter(id => {
      const box = this.querySelector<HTMLInputElement>(`#type-${id}`);
      return id === changed.value ? changed.checked : !!box?.checked;
    });
    const {success} = await this.proxy_.handler.setEnabledTypes(types);
    this.typesMessage_ =
        success ? null : {text: 'That change was not saved.', isError: true};
  }

  protected async onRevokeClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['deviceId'] || '';
    this.busy_ = `revoke-${id}`;
    const {result} = await this.proxy_.handler.revokeDevice(id);
    this.busy_ = '';
    this.accountMessage_ = result === AccountResult.kOk ?
        null :
        {text: accountResultText(result), isError: true};
  }

  protected async onBackUpSubmit_(e: Event) {
    e.preventDefault();
    const passphrase = this.take_('backup-passphrase', true);
    const confirm = this.take_('backup-confirm', true);
    if (passphrase !== confirm) {
      this.backupMessage_ = {text: 'The passphrases do not match.', isError: true};
      return;
    }
    // Why the spread: it counts characters (code points), as the browser
    // does, not UTF-16 units.
    if ([...passphrase].length < MIN_BACKUP_PASSPHRASE) {
      this.backupMessage_ = {
        text: backupResultText(BackupResult.kPassphraseTooShort),
        isError: true,
      };
      return;
    }
    this.busy_ = 'backup';
    this.backupMessage_ = {text: 'Backing up every profile…', isError: false};
    const {result, file, fileName} =
        await this.proxy_.handler.backUpNow(passphrase);
    this.busy_ = '';
    if (result !== BackupResult.kOk) {
      this.backupMessage_ = {text: backupResultText(result), isError: true};
      return;
    }
    // Why a blob download: the file is already encrypted in the browser
    // process; the page only hands it to the download shelf.
    const url =
        URL.createObjectURL(new Blob([bytesOf(file)],
                                     {type: 'application/octet-stream'}));
    const link = document.createElement('a');
    link.href = url;
    link.download = fileName;
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 60000);
    this.backupMessage_ = {
      text: `Saved ${fileName} to your downloads. Keep the passphrase: ` +
          'without it the file cannot be opened.',
      isError: false,
    };
  }

  protected async onRestoreSubmit_(e: Event) {
    e.preventDefault();
    const input = this.querySelector<HTMLInputElement>('#restore-file');
    const picked = input?.files?.[0];
    const passphrase = this.take_('restore-passphrase', true);
    if (!picked) {
      this.restoreMessage_ = {text: 'Choose a .egbak file first.', isError: true};
      return;
    }
    if (picked.size > MAX_BACKUP_BYTES) {
      this.restoreMessage_ = {
        text: backupResultText(BackupResult.kTooLarge),
        isError: true,
      };
      return;
    }
    this.busy_ = 'restore';
    this.restoreMessage_ = {text: 'Restoring…', isError: false};
    const file: BigBuffer = {
      bytes: Array.from(new Uint8Array(await picked.arrayBuffer())),
    };
    const {result, profiles, passwords} =
        await this.proxy_.handler.restoreBackup(file, passphrase);
    this.busy_ = '';
    this.restoreMessage_ = result === BackupResult.kOk ?
        {
          text: `Restored ${profiles} profiles and ${passwords} passwords.`,
          isError: false,
        } :
        {text: backupResultText(result), isError: true};
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-account-app': EgAccountAppElement;
  }
}

customElements.define(EgAccountAppElement.is, EgAccountAppElement);
