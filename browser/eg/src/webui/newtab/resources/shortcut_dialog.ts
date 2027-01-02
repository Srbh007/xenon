// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-shortcut-dialog>: add or edit one shortcut of chrome://eg-newtab.
// A modal <dialog>: the page behind is inert (focus stays inside), Esc
// closes, focus returns to the control that opened it. Fires
// shortcut-save (ShortcutSaveDetail); the app answers with saveDone().
// The browser checks the URL again (http/https, GURL::is_valid()).

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import type {NtpTile} from './eg_pages.mojom-webui.js';
import {getCss} from './shortcut_dialog.css.js';
import {getHtml} from './shortcut_dialog.html.js';

// Longest name kept; longer names are cut by the input.
export const MAX_TITLE_CHARS = 100;

export interface ShortcutSaveDetail {
  // '' when adding.
  oldUrl: string;
  title: string;
  url: string;
}

export interface EgShortcutDialogElement {
  $: {
    dialog: HTMLDialogElement,
    title: HTMLInputElement,
    url: HTMLInputElement,
  };
}

export class EgShortcutDialogElement extends CrLitElement {
  static get is() {
    return 'eg-shortcut-dialog';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      editing_: {type: Boolean},
      titleDraft_: {type: String},
      urlDraft_: {type: String},
      titleError_: {type: String},
      urlError_: {type: String},
      saveError_: {type: String},
      saving_: {type: Boolean},
    };
  }

  protected accessor editing_: boolean = false;
  protected accessor titleDraft_: string = '';
  protected accessor urlDraft_: string = '';
  protected accessor titleError_: string = '';
  protected accessor urlError_: string = '';
  protected accessor saveError_: string = '';
  protected accessor saving_: boolean = false;

  private oldUrl_: string = '';
  private returnFocus_: HTMLElement|null = null;

  showAdd(returnFocus: HTMLElement|null) {
    this.open_(null, returnFocus);
  }

  showEdit(tile: NtpTile, returnFocus: HTMLElement|null) {
    this.open_(tile, returnFocus);
  }

  // Called by the app when the browser answered shortcut-save.
  saveDone(success: boolean) {
    this.saving_ = false;
    if (success) {
      this.$.dialog.close();
      return;
    }
    this.saveError_ = this.editing_ ?
        'Could not save this shortcut. Check the web address.' :
        'Could not add this shortcut. It may already be on the page.';
  }

  private open_(tile: NtpTile|null, returnFocus: HTMLElement|null) {
    this.returnFocus_ = returnFocus;
    this.editing_ = tile !== null;
    this.oldUrl_ = tile ? tile.url : '';
    this.titleDraft_ = tile ? tile.title : '';
    this.urlDraft_ = tile ? tile.url : '';
    this.titleError_ = '';
    this.urlError_ = '';
    this.saveError_ = '';
    this.saving_ = false;
    if (!this.$.dialog.open) {
      this.$.dialog.showModal();
    }
    this.updateComplete.then(() => this.$.title.focus());
  }

  protected heading_(): string {
    return this.editing_ ? 'Edit shortcut' : 'Add shortcut';
  }

  protected maxTitleChars_(): number {
    return MAX_TITLE_CHARS;
  }

  protected titleInvalid_(): string {
    return this.titleError_ ? 'true' : 'false';
  }

  protected urlInvalid_(): string {
    return this.urlError_ ? 'true' : 'false';
  }

  protected onTitleInput_(e: Event) {
    this.titleDraft_ = (e.target as HTMLInputElement).value;
    this.titleError_ = '';
    this.saveError_ = '';
  }

  protected onUrlInput_(e: Event) {
    this.urlDraft_ = (e.target as HTMLInputElement).value;
    this.urlError_ = '';
    this.saveError_ = '';
  }

  // "example.com" becomes "https://example.com/"; only http and https.
  private normalizeUrl_(text: string): string|null {
    const trimmed = text.trim();
    if (!trimmed || /\s/.test(trimmed)) {
      return null;
    }
    const withScheme =
        /^[a-z][a-z0-9+.-]*:\/\//i.test(trimmed) ? trimmed : `https://${trimmed}`;
    try {
      const url = new URL(withScheme);
      if ((url.protocol !== 'http:' && url.protocol !== 'https:') ||
          !url.hostname) {
        return null;
      }
      return url.href;
    } catch {
      return null;
    }
  }

  protected onSubmit_(e: Event) {
    e.preventDefault();
    if (this.saving_) {
      return;
    }
    const title = this.titleDraft_.trim();
    const url = this.normalizeUrl_(this.urlDraft_);
    this.titleError_ = title ? '' : 'Type a name for this shortcut.';
    this.urlError_ = url ? '' :
                           'Type a web address, for example example.com. ' +
            'Only http and https addresses work.';
    if (!title) {
      this.$.title.focus();
      return;
    }
    if (!url) {
      this.$.url.focus();
      return;
    }
    this.saving_ = true;
    this.fire('shortcut-save', {oldUrl: this.oldUrl_, title, url});
  }

  protected onCancelClick_() {
    this.$.dialog.close();
  }

  // Esc (the dialog's cancel event) closes, as the Cancel button does.
  protected onDialogClose_() {
    this.saving_ = false;
    const target = this.returnFocus_;
    this.returnFocus_ = null;
    if (target && target.isConnected) {
      target.focus();
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-shortcut-dialog': EgShortcutDialogElement;
  }
}

customElements.define(EgShortcutDialogElement.is, EgShortcutDialogElement);
