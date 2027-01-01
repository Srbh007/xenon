// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-profiles-app>: chrome://eg-profiles (P2-14). Every Xenon profile with
// search, groups, a RAM column (placeholder until P3-16) and the link-rule
// editor. One GetPageData() call on load, then OnPageDataChanged events
// (rule W2). Every list has loading, empty and error states (rule W3).

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {ProfilesBrowserProxy} from './browser_proxy.js';
import type {LinkRule, ProfileInfo, ProfilesPageData} from './eg_pages.mojom-webui.js';
import {getCss} from './eg_profiles_app.css.js';
import {getHtml} from './eg_profiles_app.html.js';

// Architecture section 4.1 limits, checked again by the browser.
export const MAX_GROUP_CHARS = 32;
export const MAX_LINK_RULES = 200;

// Same shape eg_link_rules.cc NormalizePattern() accepts: "host.tld" or
// "*.host.tld"; no scheme, path, port or other "*". The browser decides.
const PATTERN_RE =
    /^(\*\.)?[a-z0-9]([a-z0-9-]*[a-z0-9])?(\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)*\.?$/i;
const COLOR_RE = /^#[0-9a-f]{6}$/i;

export interface ProfileGroup {
  // Empty for "No group".
  name: string;
  profiles: ProfileInfo[];
}

// One row of the editor; `error` is shown under the row.
export interface RuleDraft {
  rule: LinkRule;
  error: string;
}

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
      loadFailed_: {type: Boolean},
      query_: {type: String},
      groupFilter_: {type: String},
      editingId_: {type: String},
      groupDraft_: {type: String},
      groupError_: {type: String},
      rules_: {type: Array},
      rulesDirty_: {type: Boolean},
      status_: {type: String},
      saving_: {type: Boolean},
    };
  }

  // null is the loading state.
  protected accessor data_: ProfilesPageData|null = null;
  protected accessor loadFailed_: boolean = false;
  protected accessor query_: string = '';
  // '*' = every group, '' = profiles with no group.
  protected accessor groupFilter_: string = '*';
  // The profile whose group is being edited, or ''.
  protected accessor editingId_: string = '';
  protected accessor groupDraft_: string = '';
  protected accessor groupError_: string = '';
  protected accessor rules_: RuleDraft[] = [];
  protected accessor rulesDirty_: boolean = false;
  // Read by screen readers through the live region.
  protected accessor status_: string = '';
  protected accessor saving_: boolean = false;

  private proxy_: ProfilesBrowserProxy = ProfilesBrowserProxy.getInstance();
  private listenerId_: number|null = null;

  override connectedCallback() {
    super.connectedCallback();
    this.listenerId_ =
        this.proxy_.callbackRouter.onPageDataChanged.addListener(
            (data: ProfilesPageData) => this.setData_(data));
    this.proxy_.handler.getPageData()
        .then(({data}) => this.setData_(data))
        .catch(() => {
          this.loadFailed_ = true;
        });
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listenerId_ !== null) {
      this.proxy_.callbackRouter.removeListener(this.listenerId_);
      this.listenerId_ = null;
    }
  }

  private setData_(data: ProfilesPageData) {
    this.data_ = data;
    this.loadFailed_ = false;
    // Why keep unsaved edits: a change in another window must not wipe
    // what the user is typing here.
    if (!this.rulesDirty_) {
      this.rules_ = data.linkRules.map(rule => ({rule: {...rule}, error: ''}));
    }
  }

  // ---- Profiles list ------------------------------------------------------

  protected groupNames_(): string[] {
    const names = new Set<string>();
    for (const p of this.data_?.profiles ?? []) {
      if (p.group) {
        names.add(p.group);
      }
    }
    return [...names].sort((a, b) => a.localeCompare(b));
  }

  // The filtered profiles by group; named groups first, "No group" last.
  protected visibleGroups_(): ProfileGroup[] {
    const query = this.query_.trim().toLowerCase();
    const groups = new Map<string, ProfileInfo[]>();
    for (const p of this.data_?.profiles ?? []) {
      if (this.groupFilter_ !== '*' && p.group !== this.groupFilter_) {
        continue;
      }
      if (query && !p.name.toLowerCase().includes(query) &&
          !p.group.toLowerCase().includes(query)) {
        continue;
      }
      const list = groups.get(p.group) ?? [];
      list.push(p);
      groups.set(p.group, list);
    }
    return [...groups.entries()]
        .sort(([a], [b]) => a === '' ? 1 : b === '' ? -1 : a.localeCompare(b))
        .map(([name, profiles]) => ({name, profiles}));
  }

  protected isEditing_(p: ProfileInfo): boolean {
    return this.editingId_ === p.egProfileId;
  }

  protected canLock_(): boolean {
    return !!this.data_ && this.data_.canLock;
  }

  protected profiles_(): ProfileInfo[] {
    return this.data_ ? this.data_.profiles : [];
  }

  protected profileName_(id: string): string {
    return this.data_?.profiles.find(p => p.egProfileId === id)?.name ?? '';
  }

  // Why validate: the value goes into a style attribute.
  protected dotStyle_(p: ProfileInfo): string {
    return COLOR_RE.test(p.color) ? `--eg-profile-color: ${p.color}` : '';
  }

  protected onSearchInput_(e: Event) {
    this.query_ = (e.target as HTMLInputElement).value;
  }

  protected onGroupFilterChange_(e: Event) {
    this.groupFilter_ = (e.target as HTMLSelectElement).value;
  }

  protected onOpenClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'];
    if (id) {
      this.proxy_.handler.openProfile(id);
    }
  }

  // Turning the lock off is allowed only for this page's own profile (the
  // browser refuses the rest), so that switch is disabled elsewhere.
  protected lockDisabled_(p: ProfileInfo): boolean {
    return this.saving_ || !this.data_?.canLock ||
        (p.lockWithHello && !p.isCurrent);
  }

  protected async onLockChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const id = input.dataset['id'] ?? '';
    const p = this.data_?.profiles.find(x => x.egProfileId === id);
    if (!p) {
      return;
    }
    this.saving_ = true;
    const {success} =
        await this.proxy_.handler.setLockWithHello(id, input.checked);
    this.saving_ = false;
    if (!success) {
      // Why reset the box: the browser kept the old state.
      input.checked = p.lockWithHello;
      this.status_ = `Could not change the lock of ${p.name}.`;
      return;
    }
    this.status_ = input.checked ? `${p.name} now asks for Windows Hello.` :
                                   `${p.name} no longer asks for Windows Hello.`;
  }

  protected async onNewTemporaryClick_() {
    if (this.saving_) {
      return;
    }
    this.saving_ = true;
    this.status_ = 'Opening a temporary profile.';
    const {success} = await this.proxy_.handler.createTemporaryProfile();
    this.saving_ = false;
    this.status_ = success ?
        'Temporary profile opened. Its data is deleted when you close its ' +
            'last window.' :
        'Could not create a temporary profile. Try again.';
  }

  protected onEditGroupClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'] ?? '';
    const p = this.data_?.profiles.find(x => x.egProfileId === id);
    if (!p) {
      return;
    }
    this.editingId_ = id;
    this.groupDraft_ = p.group;
    this.groupError_ = '';
    this.updateComplete.then(() => {
      this.shadowRoot.querySelector<HTMLInputElement>('#group-input')
          ?.focus();
    });
  }

  protected onGroupInput_(e: Event) {
    this.groupDraft_ = (e.target as HTMLInputElement).value;
    this.groupError_ = [...this.groupDraft_.trim()].length > MAX_GROUP_CHARS ?
        `At most ${MAX_GROUP_CHARS} characters.` :
        '';
  }

  protected onGroupKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      e.preventDefault();
      this.saveGroup_();
    } else if (e.key === 'Escape') {
      e.preventDefault();
      this.cancelGroupEdit_();
    }
  }

  protected onGroupSaveClick_() {
    this.saveGroup_();
  }

  protected onGroupCancelClick_() {
    this.cancelGroupEdit_();
  }

  private cancelGroupEdit_() {
    const id = this.editingId_;
    this.editingId_ = '';
    this.groupError_ = '';
    this.focusButton_(`edit-${id}`);
  }

  private async saveGroup_() {
    const p =
        this.data_?.profiles.find(x => x.egProfileId === this.editingId_);
    if (!p || this.groupError_ || this.saving_) {
      return;
    }
    this.saving_ = true;
    const {success} = await this.proxy_.handler.updateProfile(
        {...p, group: this.groupDraft_.trim()});
    this.saving_ = false;
    if (!success) {
      this.groupError_ = 'Could not save the group. Try again.';
      return;
    }
    this.status_ = `Group saved for ${p.name}.`;
    this.cancelGroupEdit_();
  }

  private focusButton_(id: string) {
    this.updateComplete.then(() => {
      this.shadowRoot.querySelector<HTMLElement>(`[data-focus="${id}"]`)
          ?.focus();
    });
  }

  // ---- Link-rule editor ---------------------------------------------------

  protected onAddRuleClick_() {
    const first = this.data_?.profiles.find(p => p.isCurrent) ??
        this.data_?.profiles[0];
    if (!first || this.rules_.length >= MAX_LINK_RULES) {
      return;
    }
    this.rules_ = [
      ...this.rules_,
      {
        rule: {
          id: crypto.randomUUID(),
          pattern: '',
          egProfileId: first.egProfileId,
          enabled: true,
          createdAt: new Date(),
        },
        error: '',
      },
    ];
    this.rulesDirty_ = true;
    const index = this.rules_.length - 1;
    this.updateComplete.then(() => {
      this.shadowRoot.querySelector<HTMLInputElement>(`#pattern-${index}`)
          ?.focus();
    });
  }

  private ruleIndex_(e: Event): number {
    return Number((e.currentTarget as HTMLElement).dataset['index']);
  }

  private changeRule_(index: number, change: Partial<LinkRule>) {
    this.rules_ = this.rules_.map(
        (d, i) => i === index ? {rule: {...d.rule, ...change}, error: ''} : d);
    this.rulesDirty_ = true;
  }

  protected onPatternInput_(e: Event) {
    this.changeRule_(
        this.ruleIndex_(e), {pattern: (e.target as HTMLInputElement).value});
  }

  protected onRuleProfileChange_(e: Event) {
    this.changeRule_(
        this.ruleIndex_(e),
        {egProfileId: (e.target as HTMLSelectElement).value});
  }

  protected onRuleEnabledChange_(e: Event) {
    this.changeRule_(
        this.ruleIndex_(e), {enabled: (e.target as HTMLInputElement).checked});
  }

  protected onRemoveRuleClick_(e: Event) {
    const index = this.ruleIndex_(e);
    this.rules_ = this.rules_.filter((_, i) => i !== index);
    this.rulesDirty_ = true;
    this.status_ = 'Rule removed. Save rules to keep the change.';
    this.focusButton_('add-rule');
  }

  protected onDiscardRulesClick_() {
    this.rulesDirty_ = false;
    this.rules_ = (this.data_?.linkRules ?? [])
                      .map(rule => ({rule: {...rule}, error: ''}));
    this.status_ = 'Changes discarded.';
  }

  protected async onSaveRulesClick_() {
    if (this.saving_) {
      return;
    }
    let firstBad = -1;
    this.rules_ = this.rules_.map((d, i) => {
      const pattern = d.rule.pattern.trim();
      const error = PATTERN_RE.test(pattern) ?
          '' :
          'Enter a site like mail.example.org or *.example.org.';
      if (error && firstBad < 0) {
        firstBad = i;
      }
      return {rule: {...d.rule, pattern}, error};
    });
    if (firstBad >= 0) {
      this.status_ = 'Some rules need a fix before saving.';
      this.updateComplete.then(() => {
        this.shadowRoot.querySelector<HTMLInputElement>(`#pattern-${firstBad}`)
            ?.focus();
      });
      return;
    }
    this.saving_ = true;
    const {success} =
        await this.proxy_.handler.setLinkRules(this.rules_.map(d => d.rule));
    this.saving_ = false;
    if (!success) {
      this.status_ = 'Could not save the rules. Check each site and profile.';
      return;
    }
    this.rulesDirty_ = false;
    this.status_ = 'Rules saved.';
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-profiles-app': EgProfilesAppElement;
  }
}

customElements.define(EgProfilesAppElement.is, EgProfilesAppElement);
