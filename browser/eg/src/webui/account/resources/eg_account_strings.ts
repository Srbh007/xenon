// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Constants and user-facing text of chrome://eg-account, shared by the
// element and its template (kept apart so the two don't import each other).

import {AccountResult, BackupResult} from './eg_account.mojom-webui.js';

export type AccountMode = 'login'|'register'|'recover';

export interface StatusMessage {
  text: string;
  isError: boolean;
}

// The sync types in page order, with their labels (architecture 6.1).
export const SYNC_TYPES: Array<{id: string, label: string}> = [
  {id: 'passwords', label: 'Passwords'},
  {id: 'bookmarks', label: 'Bookmarks'},
  {id: 'settings', label: 'Settings'},
  {id: 'link_rules', label: 'Link rules'},
];

// Matches eg::backup::kMinPassphraseChars and kMaxFileBytes.
export const MIN_BACKUP_PASSPHRASE = 8;
export const MAX_BACKUP_BYTES = 64 * 1024 * 1024;

export function accountResultText(result: AccountResult): string {
  switch (result) {
    case AccountResult.kOk:
      return 'Done.';
    case AccountResult.kServerNotSetUp:
      return 'The sync server is not set up yet.';
    case AccountResult.kUnreachable:
      return 'The sync server could not be reached. Check your connection ' +
          'and try again.';
    case AccountResult.kWrongCredentials:
      return 'That email, passphrase or recovery key is not right.';
    case AccountResult.kRateLimited:
      return 'Too many tries. Wait a few minutes, then try again.';
    case AccountResult.kBadInvite:
      return 'That invite code does not work for this email.';
    case AccountResult.kNotAvailable:
      return 'Sign-in is not available in this version of Xenon yet.';
    default:
      return 'Something went wrong. Try again.';
  }
}

export function backupResultText(result: BackupResult): string {
  switch (result) {
    case BackupResult.kOk:
      return 'Done.';
    case BackupResult.kReauthFailed:
      return 'Windows sign-in was cancelled, so nothing was backed up.';
    case BackupResult.kPassphraseTooShort:
      return `Use a passphrase of at least ${MIN_BACKUP_PASSPHRASE} ` +
          'characters.';
    case BackupResult.kNotEgbak:
      return 'That file is not a Xenon backup (.egbak).';
    case BackupResult.kUnsupportedVersion:
      return 'That backup was made by a newer Xenon. Update Xenon first.';
    case BackupResult.kTooLarge:
      return 'That file is too large to be a Xenon backup.';
    case BackupResult.kWrongPassphraseOrDamaged:
      return 'Wrong passphrase, or the file is damaged.';
    case BackupResult.kBusy:
      return 'A backup or restore is already running.';
    default:
      return 'Something went wrong. Try again.';
  }
}
