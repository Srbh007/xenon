// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-rail current="memory">: the side rail of every Xenon page (R7, B6-D15).
// One link per menu route of eg_rail_routes.ts (Home, Profiles, Memory,
// Shields, Passwords, Extensions, Settings); the current page is marked with
// aria-current="page". Served at /eg-shared/rail/eg_rail.js.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {getCss} from './eg_rail.css.js';
import {getHtml} from './eg_rail.html.js';
import {RAIL_ICON_PATHS, RAIL_ROUTES} from './eg_rail_routes.js';

// One rendered rail link.
export interface RailItem {
  id: string;
  url: string;
  label: string;
  iconPath: string;
  // 'page' on the current page's link, else 'false'.
  ariaCurrent: 'page'|'false';
  // 'on' on the current page's link, else ''.
  cls: string;
}

export class EgRailElement extends CrLitElement {
  static get is() {
    return 'eg-rail';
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
      items_: {type: Array},
    };
  }

  // Route id of the page showing the rail ('' marks no link).
  accessor current: string = '';
  protected accessor items_: RailItem[] = [];

  override willUpdate(changedProperties: PropertyValues<this>) {
    super.willUpdate(changedProperties);
    if (changedProperties.has('current') || this.items_.length === 0) {
      this.items_ = RAIL_ROUTES.map(route => {
        const here = route.id === this.current;
        return {
          id: route.id,
          url: route.url,
          label: route.label,
          iconPath: RAIL_ICON_PATHS[route.icon],
          ariaCurrent: here ? 'page' : 'false',
          cls: here ? 'on' : '',
        };
      });
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-rail': EgRailElement;
  }
}

customElements.define(EgRailElement.is, EgRailElement);
