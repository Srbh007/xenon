// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {EgShortcutDialogElement} from './shortcut_dialog.js';

export function getHtml(this: EgShortcutDialogElement) {
  // clang-format off
  return html`
<dialog id="dialog" class="dialog" aria-labelledby="heading"
    @close="${this.onDialogClose_}">
  <form class="form" novalidate @submit="${this.onSubmit_}">
    <h2 id="heading">${this.heading_()}</h2>
    <div class="field">
      <label class="label" for="title">Name</label>
      <input id="title" class="input" type="text" autocomplete="off"
          maxlength="${this.maxTitleChars_()}" .value="${this.titleDraft_}"
          aria-invalid="${this.titleInvalid_()}"
          aria-describedby="title-error" @input="${this.onTitleInput_}">
      <p id="title-error" class="error" aria-live="polite">${this.titleError_}</p>
    </div>
    <div class="field">
      <label class="label" for="url">Web address</label>
      <input id="url" class="input" type="text" inputmode="url"
          autocomplete="off" spellcheck="false" placeholder="example.com"
          .value="${this.urlDraft_}" aria-invalid="${this.urlInvalid_()}"
          aria-describedby="url-error" @input="${this.onUrlInput_}">
      <p id="url-error" class="error" aria-live="polite">${this.urlError_}</p>
    </div>
    <p class="error" role="alert">${this.saveError_}</p>
    <div class="buttons">
      <button type="button" class="btn" @click="${this.onCancelClick_}">
        Cancel</button>
      <button type="submit" class="btn primary" ?disabled="${this.saving_}"
          aria-busy="${this.saving_}">Save</button>
    </div>
  </form>
</dialog>`;
  // clang-format on
}
