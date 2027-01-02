// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-page-shell current="memory">: the prototype's page shell for every
// Xenon page (R7, B6-D15): the ambient light behind the whole page (four
// radial gradients from the profile colour and the accent), the side rail on
// the left and the main glass panel holding the page (default slot). The
// shell owns the page's <main> landmark. Served at
// /eg-shared/rail/eg_shell.js. eg-welcome (first run) does not use it.

import './eg_rail.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './eg_shell.css.js';
import {getHtml} from './eg_shell.html.js';

// Why the rule is off here: the file name eg_shell.ts and the tag
// eg-page-shell are both fixed by the build 6 contract (B6-D15); pages
// import /eg-shared/rail/eg_shell.js.
// eslint-disable-next-line @webui-eslint/lit-element-structure
export class EgPageShellElement extends CrLitElement {
  static get is() {
    return 'eg-page-shell';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      current: {type: String},
      profileColor: {type: String},
    };
  }

  // Route id of the page (eg_rail_routes.ts), e.g. 'memory'.
  accessor current: string = '';
  // CSS colour of the current profile for the ambient light; '' uses the
  // accent.
  accessor profileColor: string = '';

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    if (changedProperties.has('profileColor')) {
      if (this.profileColor) {
        this.style.setProperty('--eg-profile-color', this.profileColor);
      } else {
        this.style.removeProperty('--eg-profile-color');
      }
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-page-shell': EgPageShellElement;
  }
}

customElements.define(EgPageShellElement.is, EgPageShellElement);
