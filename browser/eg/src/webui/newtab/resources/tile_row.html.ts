// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {NtpTile} from './eg_pages.mojom-webui.js';
import type {EgTileRowElement} from './tile_row.js';

export function getHtml(this: EgTileRowElement) {
  // clang-format off
  return html`
<section class="row" aria-labelledby="heading">
  <h2 id="heading" class="sr-only">${this.heading_()}</h2>
  <ul class="tiles">
    ${this.tiles.map((t: NtpTile, i: number) => html`
      <li class="tile ${this.isDragging_(i) ? 'dragging' : ''}"
          data-index="${i}" draggable="${this.isShortcuts_()}"
          @dragstart="${this.onTileDragstart_}" @dragover="${this.onTileDragover_}"
          @drop="${this.onTileDrop_}" @dragend="${this.onTileDragend_}">
        <a class="tile-link" href="${t.url}" data-index="${i}"
            draggable="false" @keydown="${this.onTileKeydown_}"
            aria-keyshortcuts="${this.isShortcuts_() ?
                'Alt+ArrowLeft Alt+ArrowRight' : ''}">
          <span class="icon" aria-hidden="true">${this.showIcon_(t) ? html`
            <img src="${this.iconUrl_(t)}" alt="" data-index="${i}"
                @error="${this.onIconError_}">` : html`
            <span class="letter">${this.letter_(t)}</span>`}
          </span>
          <span class="title">${this.label_(t)}</span>
        </a>
        <div class="actions">
          ${this.isShortcuts_() ? html`
            <button class="action" data-index="${i}"
                aria-label="Edit ${this.label_(t)}"
                title="Edit ${this.label_(t)}" @click="${this.onEditClick_}">
              <svg viewBox="0 0 24 24" aria-hidden="true">
                <path d="M4 20h4L19 9l-4-4L4 16zM14 6l4 4"></path>
              </svg>
            </button>` : ''}
          <button class="action" data-index="${i}"
              aria-label="Remove ${this.label_(t)}"
              title="Remove ${this.label_(t)}" @click="${this.onRemoveClick_}">
            <svg viewBox="0 0 24 24" aria-hidden="true">
              <path d="M6 6l12 12M18 6L6 18"></path>
            </svg>
          </button>
        </div>
      </li>`)}
    ${this.isShortcuts_() ? html`
      <li class="tile">
        <button class="tile-link add" @click="${this.onAddClick_}">
          <span class="icon" aria-hidden="true">
            <svg viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"></path></svg>
          </span>
          <span class="title">Add shortcut</span>
        </button>
      </li>` : ''}
  </ul>
  ${this.isShortcuts_() && this.isEmpty_() ? html`
    <p class="hint">Add the sites you open most. Each profile keeps its own
      shortcuts.</p>` : ''}
</section>`;
  // clang-format on
}
