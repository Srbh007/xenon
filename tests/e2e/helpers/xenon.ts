// Purpose: start the built Xenon for a test, with a throwaway user-data folder inside tests/e2e/.tmp.
// Safety: the owner's browsers and AppData are never used. EG_EXE must name the built Xenon, every
// launch passes --user-data-dir, and only processes started with that folder are ever stopped.
import { chromium, type BrowserContext, type Page } from '@playwright/test';
import { execFileSync, spawn } from 'node:child_process';
import * as fs from 'node:fs';
import * as path from 'node:path';

export const E2E_DIR = path.resolve(__dirname, '..');
const TMP_ROOT = path.join(E2E_DIR, '.tmp');

// Why: another vendor's browser here would be the owner's real one.
const FOREIGN = /[\\/](Google[\\/]Chrome|Microsoft[\\/]Edge|BraveSoftware|Vivaldi|Opera)[^\\/]*[\\/]/i;

export function egExe(): string {
  const exe = process.env.EG_EXE;
  if (!exe) throw new Error('EG_EXE is not set: point it at the built Xenon .exe');
  const full = path.resolve(exe);
  if (FOREIGN.test(full)) throw new Error('EG_EXE points at another browser; only Xenon may be tested');
  if (!fs.existsSync(full)) throw new Error('EG_EXE does not exist');
  return full;
}

export function newUserDataDir(): string {
  fs.mkdirSync(TMP_ROOT, { recursive: true });
  return fs.mkdtempSync(path.join(TMP_ROOT, 'profile-'));
}

// Why the check: a wrong argument must never delete anything outside our own temp folder.
export function removeUserDataDir(dir: string): void {
  if (!path.resolve(dir).startsWith(TMP_ROOT + path.sep)) throw new Error('refusing to delete outside .tmp');
  stopLeftovers(dir);
  fs.rmSync(dir, { recursive: true, force: true, maxRetries: 10, retryDelay: 500 });
}

const BASE_ARGS = [
  '--no-first-run',
  '--no-default-browser-check',
  // Why: test hosts resolve to the local server and never leave the PC.
  '--host-resolver-rules=MAP *.xenon.test 127.0.0.1',
];

export async function launch(userDataDir: string, args: string[] = []): Promise<BrowserContext> {
  return chromium.launchPersistentContext(userDataDir, {
    executablePath: egExe(),
    headless: false,
    viewport: null,
    chromiumSandbox: true,
    // Why: --enable-automation turns off the "save password" prompt, and the two password-store
    // switches would replace the Windows encryption that ships.
    ignoreDefaultArgs: ['--enable-automation', '--password-store=basic', '--use-mock-keychain'],
    args: [...BASE_ARGS, ...args],
  });
}

// Why: this is how Windows hands a link to the running browser (process singleton), and how a
// second profile window is opened (--profile-directory creates the profile when missing).
export function openFromOutside(userDataDir: string, url: string, profileDirectory?: string): void {
  const args = [`--user-data-dir=${userDataDir}`, ...BASE_ARGS];
  if (profileDirectory) args.push(`--profile-directory=${profileDirectory}`);
  spawn(egExe(), [...args, url], { stdio: 'ignore' }).unref();
}

export async function openAndWait(
  context: BrowserContext, userDataDir: string, url: string, profileDirectory?: string,
): Promise<Page> {
  const opened = context.waitForEvent('page', { timeout: 30_000 });
  openFromOutside(userDataDir, url, profileDirectory);
  const page = await opened;
  // Why after: a new window starts at about:blank before it has the link.
  await page.waitForURL((u) => u.href.startsWith(url), { timeout: 30_000 });
  return page;
}

// Reads and writes the pref files. Only call the writers while the browser is closed.
type Json = Record<string, any>;

function readJson(file: string): Json {
  return fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : {};
}

// Why dotted paths: pref "eg.theme.mode" is stored as {"eg":{"theme":{"mode":...}}}.
function setPref(file: string, pref: string, value: unknown): void {
  const root = readJson(file);
  const keys = pref.split('.');
  let node = root;
  for (const key of keys.slice(0, -1)) node = node[key] ??= {};
  node[keys[keys.length - 1]] = value;
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, JSON.stringify(root));
}

export const localState = (dir: string): Json => readJson(path.join(dir, 'Local State'));
export const setLocalStatePref = (dir: string, pref: string, value: unknown): void =>
  setPref(path.join(dir, 'Local State'), pref, value);
export const setProfilePref = (dir: string, pref: string, value: unknown, profile = 'Default'): void =>
  setPref(path.join(dir, profile, 'Preferences'), pref, value);

export function egProfileId(userDataDir: string, profileDirectory: string): string {
  const id = localState(userDataDir).profile?.info_cache?.[profileDirectory]?.eg_profile_id;
  if (!id) throw new Error(`no eg_profile_id for "${profileDirectory}" in Local State`);
  return id;
}

// Ids of the processes that run with this test folder (never any other browser).
export function testProcessIds(userDataDir: string): number[] {
  const script =
    'Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -and $_.CommandLine.Contains($env:EG_E2E_MATCH) ' +
    "-and $_.Name -ne 'powershell.exe' } | ForEach-Object { $_.ProcessId }";
  const out = execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', script], {
    env: { ...process.env, EG_E2E_MATCH: userDataDir }, encoding: 'utf8',
  });
  return out.split(/\s+/).filter(Boolean).map(Number);
}

function stopLeftovers(userDataDir: string): void {
  for (const pid of testProcessIds(userDataDir)) {
    try { process.kill(pid); } catch { /* already gone */ }
  }
}

// Native UI (save-password bubble, toolbar) is outside the page; see helpers/native.ps1.
export function native(userDataDir: string, action: 'click' | 'capture', value: string): void {
  const pids = testProcessIds(userDataDir).join(',');
  execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-File', path.join(__dirname, 'native.ps1'),
    '-Action', action, '-ProcessIds', pids, '-Value', value], { stdio: 'pipe', timeout: 60_000 });
}
