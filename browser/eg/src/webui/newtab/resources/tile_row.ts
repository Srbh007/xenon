// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-tile-row>: one row of site tiles on chrome://eg-newtab. kind
// "shortcuts": the user's shortcuts, edit and remove on hover or focus, drag
// or Alt+Left/Right to reorder, an "Add shortcut" tile last. kind
// "most-visited": the most visited sites with a remove button. The row only
// fires events; <eg-newtab-app> talks to the browser.
//
// Events: shortcut-add (detail: the Add button, for focus return),
// shortcut-edit ({tile, from}), shortcut-move (ShortcutMoveDetail),
// tile-remove (TileRemoveDetail).

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import type {NtpTile} from './eg_pages.mojom-webui.js';
import {getCss} from './tile_row.css.js';
import {getHtml} from './tile_row.html.js';

// How long a move or remove may take before focus stops following it.
const PENDING_FOCUS_MS = 1000;

export type TileKind = 'shortcuts'|'most-visited';

export interface ShortcutMoveDetail {
  url: string;
  index: number;
}

export interface TileRemoveDetail {
  kind: TileKind;
  tile: NtpTile;
  index: number;
}

export class EgTileRowElement extends CrLitElement {
  static get is() {
    return 'eg-tile-row';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      kind: {type: String},
      tiles: {type: Array},
      loading: {type: Boolean},
      dragIndex_: {type: Number},
      brokenIcons_: {type: Object},
    };
  }

  accessor kind: TileKind = 'shortcuts';
  accessor tiles: NtpTile[] = [];
  accessor loading: boolean = false;
  // The tile being dragged, or -1.
  protected accessor dragIndex_: number = -1;
  // Tiles whose favicon failed to load show their letter.
  protected accessor brokenIcons_: Set<string> = new Set();

  // Where focus goes after the next tiles update (a move or a remove).
  private focusUrl_: string|null = null;
  private focusIndex_: number|null = null;
  // A pending focus is dropped after this time (a failed call, or a push that
  // is not the answer), so focus never jumps later.
  private focusUntil_: number = 0;

  override updated(changed: PropertyValues<this>) {
    super.updated(changed);
    if (!changed.has('tiles')) {
      return;
    }
    if (Date.now() > this.focusUntil_) {
      this.focusUrl_ = null;
      this.focusIndex_ = null;
    }
    if (this.focusUrl_ !== null) {
      const index = this.tiles.findIndex(t => t.url === this.focusUrl_);
      this.focusUrl_ = null;
      if (index >= 0) {
        this.focusTile_(index);
      }
    } else if (this.focusIndex_ !== null) {
      const index = Math.min(this.focusIndex_, this.tiles.length - 1);
      this.focusIndex_ = null;
      if (index >= 0) {
        this.focusTile_(index);
      } else {
        this.shadowRoot.querySelector<HTMLElement>('.add')?.focus();
      }
    }
  }

  private focusTile_(index: number) {
    this.shadowRoot
        .querySelector<HTMLElement>(`.tile-link[data-index="${index}"]`)
        ?.focus();
  }

  protected isShortcuts_(): boolean {
    return this.kind === 'shortcuts';
  }

  protected heading_(): string {
    return this.isShortcuts_() ? 'Shortcuts' : 'Most visited';
  }

  protected isEmpty_(): boolean {
    return !this.loading && this.tiles.length === 0;
  }

  protected showIcon_(tile: NtpTile): boolean {
    return !this.brokenIcons_.has(tile.url);
  }

  // The local favicon database only; no network (allowGoogleServerFallback=0).
  protected iconUrl_(tile: NtpTile): string {
    return 'chrome://favicon2/?size=24&scaleFactor=1x&pageUrl=' +
        encodeURIComponent(tile.url) + '&allowGoogleServerFallback=0';
  }

  protected letter_(tile: NtpTile): string {
    const source = tile.title.trim() || this.host_(tile.url);
    return (source[0] ?? '?').toUpperCase();
  }

  protected label_(tile: NtpTile): string {
    return tile.title.trim() || this.host_(tile.url);
  }

  private host_(url: string): string {
    try {
      return new URL(url).hostname.replace(/^www\./, '');
    } catch {
      return url;
    }
  }

  protected isDragging_(index: number): boolean {
    return this.dragIndex_ === index;
  }

  private indexOf_(e: Event): number {
    const value = (e.currentTarget as HTMLElement).dataset['index'];
    return value === undefined ? -1 : Number(value);
  }

  private tileAt_(index: number): NtpTile|null {
    return this.tiles[index] ?? null;
  }

  protected onIconError_(e: Event) {
    const tile = this.tileAt_(this.indexOf_(e));
    if (tile && !this.brokenIcons_.has(tile.url)) {
      this.brokenIcons_ = new Set([...this.brokenIcons_, tile.url]);
    }
  }

  protected onAddClick_(e: Event) {
    this.fire('shortcut-add', e.currentTarget);
  }

  protected onEditClick_(e: Event) {
    const tile = this.tileAt_(this.indexOf_(e));
    if (tile) {
      this.fire('shortcut-edit', {tile, from: e.currentTarget});
    }
  }

  protected onRemoveClick_(e: Event) {
    const index = this.indexOf_(e);
    const tile = this.tileAt_(index);
    if (!tile) {
      return;
    }
    this.focusIndex_ = index;
    this.focusUntil_ = Date.now() + PENDING_FOCUS_MS;
    this.fire('tile-remove', {kind: this.kind, tile, index});
  }

  private move_(from: number, to: number) {
    const tile = this.tileAt_(from);
    if (!tile || to < 0 || to >= this.tiles.length || to === from) {
      return;
    }
    this.focusUrl_ = tile.url;
    this.focusUntil_ = Date.now() + PENDING_FOCUS_MS;
    this.fire('shortcut-move', {url: tile.url, index: to});
  }

  // Alt+Left/Right moves a focused shortcut (the keyboard path for drag).
  protected onTileKeydown_(e: KeyboardEvent) {
    if (!this.isShortcuts_() || !e.altKey ||
        (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight')) {
      return;
    }
    e.preventDefault();
    const from = this.indexOf_(e);
    const rtl = getComputedStyle(this).direction === 'rtl';
    const step = (e.key === 'ArrowRight') !== rtl ? 1 : -1;
    this.move_(from, from + step);
  }

  protected onTileDragstart_(e: DragEvent) {
    if (!this.isShortcuts_()) {
      return;
    }
    const index = this.indexOf_(e);
    const tile = this.tileAt_(index);
    if (!tile || !e.dataTransfer) {
      return;
    }
    this.dragIndex_ = index;
    e.dataTransfer.effectAllowed = 'move';
    e.dataTransfer.setData('text/uri-list', tile.url);
  }

  protected onTileDragover_(e: DragEvent) {
    if (this.dragIndex_ < 0) {
      return;
    }
    e.preventDefault();
    if (e.dataTransfer) {
      e.dataTransfer.dropEffect = 'move';
    }
  }

  protected onTileDrop_(e: DragEvent) {
    if (this.dragIndex_ < 0) {
      return;
    }
    e.preventDefault();
    const from = this.dragIndex_;
    this.dragIndex_ = -1;
    this.move_(from, this.indexOf_(e));
  }

  protected onTileDragend_() {
    this.dragIndex_ = -1;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-tile-row': EgTileRowElement;
  }
}

customElements.define(EgTileRowElement.is, EgTileRowElement);
