// Purpose: P4-16: on a fresh install, one log in brings 50 profiles and their bookmarks back within
// 5 minutes (DM6), and the ApiSyncVaultProvider flag stays off.
// Needs EG_SYNC_BIN = a built services/eg-sync server (go build ./cmd/server). It runs locally with
// a throwaway database and secrets. EG_E2E_SYNC_PROFILES lowers the count for a trial run.
import { test, expect, type BrowserContext, type Page } from '@playwright/test';
import { execFileSync, spawn, type ChildProcess } from 'node:child_process';
import { randomBytes } from 'node:crypto';
import * as fs from 'node:fs';
import * as net from 'node:net';
import * as path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import {
  egProfileId, launch, localState, newUserDataDir, openAndWait, removeUserDataDir, setLocalStatePref,
} from './helpers/xenon';
import { startServer, type TestServer } from './helpers/server';
import { NAMES } from './helpers/pages';

const PROFILES = Number(process.env.EG_E2E_SYNC_PROFILES ?? 50);
const EMAIL = 'e2e@xenon.test';
const PASSPHRASE = randomBytes(18).toString('base64url');
const LIMIT_MS = 5 * 60_000;

const freePort = () => new Promise<number>((resolve) => {
  const s = net.createServer().listen(0, '127.0.0.1', () => {
    const { port } = s.address() as net.AddressInfo;
    s.close(() => resolve(port));
  });
});

async function startSync(bin: string, dataDir: string) {
  const port = await freePort();
  const env = {
    ...process.env,
    EG_SYNC_PORT: String(port),
    EG_SYNC_DB_PATH: path.join(dataDir, 'eg-sync.db'),
    EG_SYNC_JWT_SECRET: `${randomBytes(64).toString('base64')}`,
    EG_SYNC_PRELOGIN_SECRET: `${randomBytes(32).toString('base64')}`,
    EG_SYNC_TRUSTED_PROXY: '',
  };
  const server: ChildProcess = spawn(bin, [], { env, stdio: 'ignore' });
  const url = `http://127.0.0.1:${port}`;
  const stop = () => new Promise<void>((resolve) => {
    if (server.exitCode !== null || !server.pid) return resolve();
    server.once('exit', () => resolve());
    server.kill();
  });
  try {
    await expect.poll(() => fetch(`${url}/health`).then((r) => r.status).catch(() => 0)).toBe(200);
    const printed = execFileSync(bin, ['invite', '-email', EMAIL], { env, encoding: 'utf8' });
    return { url, invite: printed.trim().split(/\s+/).pop()!, stop };
  } catch (error) {
    await stop();
    throw error;
  }
}

// What the server holds per vault. Objects are encrypted, so this counts them: everything but the
// key envelope is the profile's data (a head plus at least one commit).
function uploaded(db: string): { ready: string[]; stamp: string } {
  const handle = new DatabaseSync(db, { readOnly: true });
  try {
    const rows = handle.prepare(
      'SELECT vault_uuid AS vault, COUNT(*) AS objects, group_concat(revision) AS revisions ' +
      "FROM vault_objects WHERE id <> 'helium-vault-key-envelope-v1' GROUP BY vault_uuid ORDER BY vault_uuid",
    ).all() as { vault: string; objects: number; revisions: string }[];
    return {
      ready: rows.filter((r) => r.objects >= 2).map((r) => r.vault),
      stamp: JSON.stringify(rows),
    };
  } finally {
    handle.close();
  }
}

// Waits until every expected vault has its data and no write has happened for 30 s.
async function waitForUpload(db: string, vaults: string[]): Promise<void> {
  let last = '';
  let since = Date.now();
  await expect.poll(() => {
    const now = uploaded(db);
    if (now.stamp !== last) [last, since] = [now.stamp, Date.now()];
    const missing = vaults.filter((v) => !now.ready.includes(v)).length;
    return missing === 0 && Date.now() - since >= 30_000;
  }, { message: 'every profile uploaded', timeout: 15 * 60_000, intervals: [5000] }).toBe(true);
}

async function accountPage(context: BrowserContext): Promise<Page> {
  const page = context.pages()[0] ?? (await context.newPage());
  await page.goto('chrome://eg-account');
  await page.getByLabel(NAMES.email).fill(EMAIL);
  await page.getByLabel(NAMES.passphrase).first().fill(PASSPHRASE);
  return page;
}

const profileNames = (dir: string): string[] =>
  Object.values<any>(localState(dir).profile?.info_cache ?? {}).map((p) => p.name).sort();

const bookmarked = (dir: string): number =>
  Object.keys(localState(dir).profile?.info_cache ?? {}).filter((p) => {
    const file = path.join(dir, p, 'Bookmarks');
    return fs.existsSync(file) && fs.readFileSync(file, 'utf8').includes('site.xenon.test');
  }).length;

test('fresh install, one log in, every profile restored', async () => {
  const bin = process.env.EG_SYNC_BIN;
  test.skip(!bin, 'EG_SYNC_BIN is not set (a built eg-sync server)');
  const source = newUserDataDir();
  const fresh = newUserDataDir();
  const data = newUserDataDir();
  let site: TestServer | undefined;
  let sync: Awaited<ReturnType<typeof startSync>> | undefined;
  try {
    site = await startServer();
    sync = await startSync(bin!, data);
    // Source PC: profiles with one bookmark each, then an account that uploads them.
    const directories = Array.from({ length: PROFILES }, (_, i) => (i === 0 ? 'Default' : `Profile ${i}`));
    setLocalStatePref(source, 'eg.sync.server_url', sync.url);
    let context = await launch(source);
    for (const directory of directories.slice(1)) {
      await openAndWait(context, source, site.url('site.xenon.test', '/who'), directory);
    }
    await context.close();
    for (const directory of directories) {
      fs.writeFileSync(path.join(source, directory, 'Bookmarks'), JSON.stringify({
        version: 1,
        roots: {
          bookmark_bar: { type: 'folder', name: 'Bookmarks bar', id: '1', children: [
            { type: 'url', id: '5', name: directory, url: 'http://site.xenon.test/' }] },
          other: { type: 'folder', name: 'Other bookmarks', id: '2', children: [] },
          synced: { type: 'folder', name: 'Mobile bookmarks', id: '3', children: [] },
        },
      }));
    }
    context = await launch(source);
    for (const directory of directories.slice(1)) {
      await openAndWait(context, source, site.url('site.xenon.test', '/who'), directory);
    }
    let page = await accountPage(context);
    await page.getByLabel(NAMES.confirmPassphrase).fill(PASSPHRASE);
    await page.getByLabel(NAMES.invite).fill(sync.invite);
    await page.getByRole('button', { name: NAMES.createAccount }).click();
    // Why: every profile's vault (uuid = eg_profile_id) must reach the server before the switch.
    await waitForUpload(path.join(data, 'eg-sync.db'), directories.map((d) => egProfileId(source, d)));
    const names = profileNames(source);
    await context.close();

    // Fresh install.
    setLocalStatePref(fresh, 'eg.sync.server_url', sync.url);
    context = await launch(fresh);
    page = await accountPage(context);
    const started = Date.now();
    await page.getByRole('button', { name: NAMES.login }).click();
    await expect.poll(() => profileNames(fresh).length, { timeout: LIMIT_MS, intervals: [5000] })
      .toBe(PROFILES);
    await expect.poll(() => bookmarked(fresh), {
      timeout: Math.max(1, LIMIT_MS - (Date.now() - started)), intervals: [5000],
    }).toBe(PROFILES);
    expect(profileNames(fresh)).toEqual(names);

    const version = await context.newPage();
    await version.goto('chrome://version');
    await expect(version.locator('#command_line')).not.toContainText('ApiSyncVaultProvider');
    await context.close();
    expect(JSON.stringify(localState(fresh).browser?.enabled_labs_experiments ?? []))
      .not.toMatch(/sync-vault-provider|ApiSyncVaultProvider/i);
  } finally {
    await sync?.stop();
    await site?.close();
    for (const dir of [source, fresh, data]) removeUserDataDir(dir);
  }
});
