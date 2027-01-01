// Copyright 2026 Electro Global. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Purpose: chrome://eg-welcome (P2-15). One Mojo call on load lists the
// Chrome profiles (rule W2); import progress arrives as WelcomePage events.
// DOM is built with textContent only (Trusted Types stay on).

import type {ChromeProfileSource} from './eg_pages.mojom-webui.js';
import {WelcomePageCallbackRouter, WelcomePageHandlerFactory, WelcomePageHandlerRemote} from './eg_pages.mojom-webui.js';

function byId<T extends HTMLElement>(id: string): T {
  const el = document.getElementById(id);
  if (!el) {
    throw new Error(`eg-welcome: missing #${id}`);
  }
  return el as T;
}

const handler = new WelcomePageHandlerRemote();
const router = new WelcomePageCallbackRouter();
WelcomePageHandlerFactory.getRemote().createWelcomePageHandler(
    router.$.bindNewPipeAndPassRemote(),
    handler.$.bindNewPipeAndPassReceiver());

const sourcesBox = byId<HTMLElement>('sources');
const loading = byId<HTMLElement>('sources-loading');
const empty = byId<HTMLElement>('sources-empty');
const failed = byId<HTMLElement>('sources-failed');
const set = byId<HTMLFieldSetElement>('sources-set');
const list = byId<HTMLUListElement>('sources-list');
const importButton = byId<HTMLButtonElement>('import-button');
const status = byId<HTMLElement>('import-status');
const doneButton = byId<HTMLButtonElement>('done-button');
const servicesSwitch = byId<HTMLInputElement>('services-switch');

// Why a map: events name the source by id; the row shows its result.
const results = new Map<string, HTMLElement>();
const pending = new Set<string>();

function checkedIds(): string[] {
  return Array.from(list.querySelectorAll<HTMLInputElement>('input:checked'))
      .map(box => box.value);
}

function updateImportButton() {
  importButton.disabled = pending.size > 0 || checkedIds().length === 0;
  // Why: leaving mid-import would hide which profiles failed.
  doneButton.disabled = pending.size > 0;
}

function showSources(sources: ChromeProfileSource[]) {
  loading.hidden = true;
  sourcesBox.removeAttribute('aria-busy');
  if (sources.length === 0) {
    empty.hidden = false;
    return;
  }
  for (const source of sources) {
    const row = document.createElement('li');
    row.className = 'eg-row welcome-source';
    const box = document.createElement('input');
    box.type = 'checkbox';
    box.id = `source-${source.sourceId}`;
    box.value = source.sourceId;
    // Why all on: the main action is "import everything" (design.md 4).
    box.checked = true;
    box.addEventListener('change', updateImportButton);
    const label = document.createElement('label');
    label.htmlFor = box.id;
    label.textContent = source.name;
    const csv = document.createElement('button');
    csv.type = 'button';
    csv.className = 'eg-btn';
    csv.textContent = 'Add passwords CSV';
    csv.setAttribute('aria-label', `Add passwords CSV for ${source.name}`);
    csv.setAttribute('aria-describedby', 'passwords-help');
    csv.addEventListener('click', () => choosePasswords(source, csv));
    const result = document.createElement('span');
    result.className = 'eg-muted welcome-result';
    // Why polite: each row's result is announced when it changes.
    result.setAttribute('aria-live', 'polite');
    results.set(source.sourceId, result);
    row.append(box, label, csv, result);
    list.append(row);
  }
  set.hidden = false;
  updateImportButton();
}

// Why the browser picks the file: the page only ever learns its name, the
// path stays in the browser for the import.
async function choosePasswords(
    source: ChromeProfileSource, button: HTMLButtonElement) {
  button.disabled = true;
  button.setAttribute('aria-busy', 'true');
  try {
    const {fileName} = await handler.choosePasswordsCsv(source.sourceId);
    button.textContent =
        fileName ? `Passwords: ${fileName}` : 'Add passwords CSV';
    button.setAttribute(
        'aria-label',
        fileName ? `Passwords: ${fileName}, for ${source.name}. Change file` :
                   `Add passwords CSV for ${source.name}`);
  } finally {
    button.disabled = false;
    button.removeAttribute('aria-busy');
  }
}

function setResult(sourceId: string, text: string, state: string) {
  const result = results.get(sourceId);
  if (!result) {
    return;
  }
  result.textContent = text;
  result.dataset['state'] = state;
}

router.onImportProgress.addListener((sourceId: string, percent: number) => {
  setResult(sourceId, `Importing… ${percent}%`, 'busy');
});

router.onImportFinished.addListener((sourceId: string, success: boolean) => {
  pending.delete(sourceId);
  setResult(
      sourceId,
      success ? 'Imported into a new profile' :
                'Not imported. Close Chrome and try again.',
      success ? 'done' : 'failed');
  if (pending.size === 0) {
    importButton.removeAttribute('aria-busy');
    status.textContent = 'Import finished.';
  }
  updateImportButton();
});

importButton.addEventListener('click', () => {
  const ids = checkedIds();
  if (ids.length === 0) {
    return;
  }
  for (const id of ids) {
    pending.add(id);
    setResult(id, 'Waiting…', 'busy');
  }
  importButton.setAttribute('aria-busy', 'true');
  status.textContent = 'Importing from Chrome…';
  updateImportButton();
  handler.importChromeProfiles(ids);
});

doneButton.addEventListener('click', async () => {
  doneButton.disabled = true;
  doneButton.setAttribute('aria-busy', 'true');
  // Why wait for the reply: the prefs are saved before the page goes away.
  await handler.finishWelcome(servicesSwitch.checked);
  // Why the new tab page: the welcome page is shown only until Done.
  window.location.href = 'chrome://newtab/';
});

handler.getChromeProfiles()
    .then(({sources}) => showSources(sources))
    .catch(() => {
      loading.hidden = true;
      sourcesBox.removeAttribute('aria-busy');
      failed.hidden = false;
    });
