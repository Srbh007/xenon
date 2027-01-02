// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-toast>: the prototype's toast, a glass pill at the bottom centre that
// says what just happened, with an optional action ("Undo"). One at a time:
// a new show() replaces the visible toast. Served at
// /eg-shared/rail/eg_toast.js.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './eg_toast.css.js';
import {getHtml} from './eg_toast.html.js';

// How long a toast stays up (the brief: 6 s).
export const TOAST_DURATION_MS = 6000;

export class EgToastElement extends CrLitElement {
  static get is() {
    return 'eg-toast';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      message_: {type: String},
      actionLabel_: {type: String},
      open_: {type: Boolean},
    };
  }

  protected accessor message_: string = '';
  protected accessor actionLabel_: string = '';
  protected accessor open_: boolean = false;
  private timer_: number|null = null;
  private resolve_: ((actionClicked: boolean) => void)|null = null;

  // Shows `message` for 6 s. Resolves true when the user clicks the action
  // button, false when the toast times out, is hidden or is replaced.
  show(message: string, actionLabel?: string): Promise<boolean> {
    this.finish_(false);
    this.message_ = message;
    this.actionLabel_ = actionLabel || '';
    this.open_ = true;
    this.timer_ = setTimeout(() => this.finish_(false), TOAST_DURATION_MS);
    return new Promise<boolean>(resolve => {
      this.resolve_ = resolve;
    });
  }

  // Hides the visible toast, if any; its promise resolves false.
  hide() {
    this.finish_(false);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    this.finish_(false);
  }

  protected onActionClick_() {
    this.finish_(true);
  }

  private finish_(actionClicked: boolean) {
    if (this.timer_ !== null) {
      clearTimeout(this.timer_);
      this.timer_ = null;
    }
    this.open_ = false;
    const resolve = this.resolve_;
    this.resolve_ = null;
    if (resolve) {
      resolve(actionClicked);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-toast': EgToastElement;
  }
}

customElements.define(EgToastElement.is, EgToastElement);
