// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-profiles-app>: the root of chrome://eg-profiles. Makes the one
// GetPageData() call on load and then follows OnPageDataChanged (rule W2).

import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {ProfilesBrowserProxy} from './browser_proxy.js';
import type {ProfilesPageData} from './eg_pages.mojom-webui.js';
import {getCss} from './eg_profiles_app.css.js';
import {getHtml} from './eg_profiles_app.html.js';

export class EgProfilesAppElement extends CrLitElement {
  static get is() {
    return 'eg-profiles-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      data_: {type: Object},
    };
  }

  // Why null: null is the loading state (rule W3).
  protected accessor data_: ProfilesPageData|null = null;
  private proxy_: ProfilesBrowserProxy = ProfilesBrowserProxy.getInstance();
  private listenerId_: number|null = null;

  override connectedCallback() {
    super.connectedCallback();
    this.listenerId_ =
        this.proxy_.callbackRouter.onPageDataChanged.addListener(
            (data: ProfilesPageData) => {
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
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-profiles-app': EgProfilesAppElement;
  }
}

customElements.define(EgProfilesAppElement.is, EgProfilesAppElement);
