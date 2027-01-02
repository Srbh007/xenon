// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// <eg-profiles-app>: chrome://eg-profiles (P2-14, build 6 L16). The
// prototype PROFILES layout inside <eg-page-shell>: header, search, group
// segment, one card per profile (Google photo or initial, name, email, open
// state and RAM, group, Open/Close) with a menu for the profile's settings,
// the link-rule editor and the Xenon account backup card. One GetPageData()
// call on load, then OnPageDataChanged events (rule W2). Every list has
// loading, empty and error states (rule W3).

import '/eg-shared/rail/eg_shell.js';
import '/eg-shared/rail/eg_toast.js';

import type {EgToastElement} from '/eg-shared/rail/eg_toast.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {ProfilesBrowserProxy} from './browser_proxy.js';
import type {LinkRule, ProfileInfo, ProfilesPageData} from './eg_pages.mojom-webui.js';
import {getCss} from './eg_profiles_app.css.js';
import {getHtml} from './eg_profiles_app.html.js';

// Architecture section 4.1 limits, checked again by the browser.
export const MAX_GROUP_CHARS = 32;
export const MAX_LINK_RULES = 200;

// Why a gap: each profile starts its own processes; opening them one at a
// time keeps the PC responsive and lets the memory budget react.
const OPEN_ALL_GAP_MS = 1000;

// Same shape eg_link_rules.cc NormalizePattern() accepts: "host.tld" or
// "*.host.tld"; no scheme, path, port or other "*". The browser decides.
const PATTERN_RE =
    /^(\*\.)?[a-z0-9]([a-z0-9-]*[a-z0-9])?(\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)*\.?$/i;
const COLOR_RE = /^#[0-9a-f]{6}$/i;
// tokens.css --eg-profile-1, for the colour field of a profile with none.
const DEFAULT_COLOR = '#7C3AED';

// The group segment: '*' = every group, '' = profiles with no group.
export const ALL_GROUPS = '*';

export interface GroupChoice {
  value: string;
  label: string;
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
      menuId_: {type: String},
      groupDraft_: {type: String},
      groupError_: {type: String},
      rules_: {type: Array},
      rulesDirty_: {type: Boolean},
      status_: {type: String},
      saving_: {type: Boolean},
      openingAll_: {type: Boolean},
    };
  }

  // null is the loading state.
  protected accessor data_: ProfilesPageData|null = null;
  protected accessor loadFailed_: boolean = false;
  protected accessor query_: string = '';
  protected accessor groupFilter_: string = ALL_GROUPS;
  // The profile whose settings menu is open, or ''.
  protected accessor menuId_: string = '';
  protected accessor groupDraft_: string = '';
  protected accessor groupError_: string = '';
  protected accessor rules_: RuleDraft[] = [];
  protected accessor rulesDirty_: boolean = false;
  // Read by screen readers through the live region.
  protected accessor status_: string = '';
  protected accessor saving_: boolean = false;
  protected accessor openingAll_: boolean = false;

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
    // A group that no longer exists falls back to "All".
    if (this.groupFilter_ !== ALL_GROUPS &&
        !this.groupChoices_().some(c => c.value === this.groupFilter_)) {
      this.groupFilter_ = ALL_GROUPS;
    }
    if (this.menuId_ && !this.findProfile_(this.menuId_)) {
      this.menuId_ = '';
    }
  }

  // Shows `message` in the toast and the live region. Resolves true when
  // `actionLabel` was clicked.
  private say_(message: string, actionLabel?: string): Promise<boolean> {
    this.status_ = message;
    const toast = this.shadowRoot.querySelector<EgToastElement>('#toast');
    return toast ? toast.show(message, actionLabel) : Promise.resolve(false);
  }

  private findProfile_(id: string): ProfileInfo|undefined {
    return this.data_?.profiles.find(p => p.egProfileId === id);
  }

  private profileOf_(e: Event): ProfileInfo|undefined {
    return this.findProfile_(
        (e.currentTarget as HTMLElement).dataset['id'] ?? '');
  }

  // ---- Header, search and groups -----------------------------------------

  protected currentColor_(): string {
    const color = this.data_?.profiles.find(p => p.isCurrent)?.color ?? '';
    return COLOR_RE.test(color) ? color : '';
  }

  protected groupChoices_(): GroupChoice[] {
    const names = new Set<string>();
    let ungrouped = false;
    for (const p of this.data_?.profiles ?? []) {
      if (p.group) {
        names.add(p.group);
      } else {
        ungrouped = true;
      }
    }
    const choices: GroupChoice[] = [{value: ALL_GROUPS, label: 'All'}];
    for (const name of [...names].sort((a, b) => a.localeCompare(b))) {
      choices.push({value: name, label: name});
    }
    // Why only next to named groups: with no group anywhere "No group"
    // would equal "All".
    if (ungrouped && names.size > 0) {
      choices.push({value: '', label: 'No group'});
    }
    return choices;
  }

  protected isGroupSelected_(choice: GroupChoice): boolean {
    return this.groupFilter_ === choice.value;
  }

  // The profiles that match the search and the group, in the browser's
  // order (by name).
  protected visibleProfiles_(): ProfileInfo[] {
    const query = this.query_.trim().toLowerCase();
    return (this.data_?.profiles ?? []).filter(p => {
      if (this.groupFilter_ !== ALL_GROUPS && p.group !== this.groupFilter_) {
        return false;
      }
      return !query || p.name.toLowerCase().includes(query) ||
          p.email.toLowerCase().includes(query) ||
          p.group.toLowerCase().includes(query);
    });
  }

  protected countText_(): string {
    const open = (this.data_?.profiles ?? []).filter(p => p.isOpen).length;
    return `${this.visibleProfiles_().length} shown, ${open} open`;
  }

  // "Open all of <group>" shows for a named group with a closed profile
  // that can open without a prompt.
  protected showOpenAll_(): boolean {
    return this.groupFilter_ !== ALL_GROUPS && this.groupFilter_ !== '' &&
        this.openAllTargets_().length > 0;
  }

  private openAllTargets_(): ProfileInfo[] {
    return (this.data_?.profiles ?? [])
        .filter(
            p => p.group === this.groupFilter_ && !p.isOpen &&
                !p.lockWithHello);
  }

  protected onSearchInput_(e: Event) {
    this.query_ = (e.target as HTMLInputElement).value;
  }

  protected onGroupClick_(e: Event) {
    this.groupFilter_ = (e.currentTarget as HTMLElement).dataset['group'] ?? '';
  }

  protected onPickerClick_() {
    this.proxy_.handler.openProfilePicker();
  }

  // Why the picker: it owns Chromium's "Add profile" flow (name, colour,
  // Google sign-in), so a new profile is made the same way as in Chrome.
  protected onNewProfileClick_() {
    this.proxy_.handler.openProfilePicker();
    this.say_('Pick Add in the profile picker to make a new profile.');
  }

  protected async onNewTemporaryClick_() {
    if (this.saving_) {
      return;
    }
    this.saving_ = true;
    this.status_ = 'Opening a temporary profile.';
    const {success} = await this.proxy_.handler.createTemporaryProfile();
    this.saving_ = false;
    this.say_(
        success ? 'Temporary profile opened. Its data is deleted when you ' +
                'close its last window.' :
                  'Could not create a temporary profile. Try again.');
  }

  protected async onOpenAllClick_() {
    const group = this.groupFilter_;
    const targets = this.openAllTargets_();
    if (this.openingAll_ || targets.length === 0) {
      return;
    }
    this.openingAll_ = true;
    this.say_(`Opening ${targets.length} profiles of ${group}.`);
    for (const [i, p] of targets.entries()) {
      if (i > 0) {
        await new Promise(resolve => setTimeout(resolve, OPEN_ALL_GAP_MS));
      }
      this.proxy_.handler.openProfile(p.egProfileId);
    }
    this.openingAll_ = false;
  }

  // ---- Cards --------------------------------------------------------------

  protected initial_(p: ProfileInfo): string {
    return ([...p.name.trim()][0] ?? '?').toUpperCase();
  }

  // Why validate: the value goes into a style attribute.
  protected colorStyle_(p: ProfileInfo): string {
    return COLOR_RE.test(p.color) ? `--eg-profile-color: ${p.color}` : '';
  }

  protected emailText_(p: ProfileInfo): string {
    return p.email || 'No Google account yet';
  }

  protected statusText_(p: ProfileInfo): string {
    if (!p.isOpen) {
      return 'Closed, 0 MB';
    }
    // Why no number before the first memory check: 0 MB would be wrong.
    return p.memoryMb > 0 ? `Open, ${p.memoryMb} MB` : 'Open';
  }

  protected switchLabel_(p: ProfileInfo): string {
    return p.isCurrent ? 'This window' : `Switch to ${p.name}`;
  }

  // The colour field needs a value; a profile without a colour shows the
  // first profile colour of the palette.
  protected colorValue_(p: ProfileInfo): string {
    return COLOR_RE.test(p.color) ? p.color : DEFAULT_COLOR;
  }

  protected isMenuOpen_(p: ProfileInfo): boolean {
    return this.menuId_ === p.egProfileId;
  }

  protected onOpenClick_(e: Event) {
    const p = this.profileOf_(e);
    if (!p) {
      return;
    }
    if (p.lockWithHello && !p.isOpen) {
      // Why the picker: a locked profile opens only after its Windows Hello
      // prompt, which the picker shows when the profile is picked.
      this.proxy_.handler.openProfilePicker();
      this.say_(`Pick ${p.name} in the profile picker. It asks for ` +
          'Windows Hello first.');
      return;
    }
    this.proxy_.handler.openProfile(p.egProfileId);
    if (!p.isOpen) {
      this.say_(`${p.name} is opening in its own window.`);
    }
  }

  protected async onCloseClick_(e: Event) {
    const p = this.profileOf_(e);
    if (!p) {
      return;
    }
    // Why ask first: closing this profile closes this page too, and a
    // temporary profile's data is deleted with its last window.
    if (p.isTemporary || p.isCurrent) {
      const question = p.isTemporary ?
          `Close ${p.name}? It is temporary: its tabs, cookies and ` +
              'history are deleted.' :
          `Close every window of ${p.name}, this one too?`;
      if (!await this.say_(question, 'Close')) {
        return;
      }
    }
    this.proxy_.handler.closeProfile(p.egProfileId);
    if (!p.isCurrent) {
      this.say_(`${p.name} closed. Its memory is free again.`);
    }
  }

  protected onMenuClick_(e: Event) {
    const p = this.profileOf_(e);
    if (!p) {
      return;
    }
    if (this.menuId_ === p.egProfileId) {
      this.closeMenu_();
      return;
    }
    this.menuId_ = p.egProfileId;
    this.groupDraft_ = p.group;
    this.groupError_ = '';
    this.updateComplete.then(() => {
      this.shadowRoot.querySelector<HTMLInputElement>('#group-input')
          ?.focus();
    });
  }

  protected onMenuKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.preventDefault();
      this.closeMenu_();
    }
  }

  protected onMenuDoneClick_() {
    this.closeMenu_();
  }

  private closeMenu_() {
    const id = this.menuId_;
    this.menuId_ = '';
    this.groupError_ = '';
    this.focusButton_(`menu-${id}`);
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
    }
  }

  protected onGroupSaveClick_() {
    this.saveGroup_();
  }

  private async saveGroup_() {
    const p = this.findProfile_(this.menuId_);
    if (!p || this.groupError_ || this.saving_) {
      return;
    }
    if (await this.saveProfile_({...p, group: this.groupDraft_.trim()})) {
      this.say_(`Group saved for ${p.name}.`);
    } else {
      this.groupError_ = 'Could not save the group. Try again.';
    }
  }

  protected async onColorChange_(e: Event) {
    const p = this.profileOf_(e);
    const color = (e.target as HTMLInputElement).value;
    if (!p || !COLOR_RE.test(color)) {
      return;
    }
    this.say_(
        await this.saveProfile_({...p, color}) ?
            `Colour saved for ${p.name}.` :
            `Could not save the colour of ${p.name}.`);
  }

  protected async onStartupChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const p = this.profileOf_(e);
    if (!p) {
      return;
    }
    const on = input.checked;
    if (!await this.saveProfile_({...p, openAtStartup: on})) {
      input.checked = p.openAtStartup;
      this.say_(`Could not change the startup setting of ${p.name}.`);
      return;
    }
    this.say_(
        on ? `${p.name} opens when Xenon starts.` :
             `${p.name} no longer opens when Xenon starts.`);
  }

  // Saves one profile's settings; false if the browser refused.
  private async saveProfile_(info: ProfileInfo): Promise<boolean> {
    if (this.saving_) {
      return false;
    }
    this.saving_ = true;
    const {success} = await this.proxy_.handler.updateProfile(info);
    this.saving_ = false;
    return success;
  }

  // Turning the lock off is allowed only for this page's own profile (the
  // browser refuses the rest), so that switch is disabled elsewhere.
  protected lockDisabled_(p: ProfileInfo): boolean {
    return this.saving_ || !this.data_?.canLock ||
        (p.lockWithHello && !p.isCurrent);
  }

  protected canLock_(): boolean {
    return !!this.data_ && this.data_.canLock;
  }

  protected async onLockChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const p = this.profileOf_(e);
    if (!p) {
      return;
    }
    this.saving_ = true;
    const {success} = await this.proxy_.handler.setLockWithHello(
        p.egProfileId, input.checked);
    this.saving_ = false;
    if (!success) {
      // Why reset the box: the browser kept the old state.
      input.checked = p.lockWithHello;
      this.say_(`Could not change the lock of ${p.name}.`);
      return;
    }
    this.say_(
        input.checked ? `${p.name} now asks for Windows Hello.` :
                        `${p.name} no longer asks for Windows Hello.`);
  }

  private focusButton_(id: string) {
    this.updateComplete.then(() => {
      this.shadowRoot.querySelector<HTMLElement>(`[data-focus="${id}"]`)
          ?.focus();
    });
  }

  // ---- Link-rule editor ---------------------------------------------------

  protected profiles_(): ProfileInfo[] {
    return this.data_ ? this.data_.profiles : [];
  }

  protected profileName_(id: string): string {
    return this.findProfile_(id)?.name ?? '';
  }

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
      this.say_('Could not save the rules. Check each site and profile.');
      return;
    }
    this.rulesDirty_ = false;
    this.say_('Rules saved.');
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'eg-profiles-app': EgProfilesAppElement;
  }
}

customElements.define(EgProfilesAppElement.is, EgProfilesAppElement);
