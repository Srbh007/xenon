// Purpose: P2-18, profiles: a link from another app opens in the profile its link rule names (DM7),
// and every Chrome profile is imported at once (P2-12).
import { test, expect, type Page } from '@playwright/test';
import * as fs from 'node:fs';
import * as path from 'node:path';
import {
  egProfileId, launch, localState, newUserDataDir, openAndWait, removeUserDataDir, setLocalStatePref,
} from './helpers/xenon';
import { startServer, type TestServer } from './helpers/server';
import { NAMES } from './helpers/pages';

const WORK = 'Profile 1';

test('link rule: a matching link opens in its profile, others do not', async () => {
  const dir = newUserDataDir();
  let server: TestServer | undefined;
  try {
    server = await startServer();
    const { url: at } = server;
    const ruled = (q = '') => at('work.xenon.test', `/who${q}`);
    const other = (q = '') => at('other.xenon.test', `/who${q}`);
    // Session 1: two profiles, each stores its own name for both hosts.
    let context = await launch(dir);
    const home = context.pages()[0] ?? (await context.newPage());
    for (const url of [ruled, other]) {
      await openAndWait(context, dir, url('?mark=work'), WORK);
      await home.goto(url('?mark=home'));
    }
    await context.close();

    setLocalStatePref(dir, 'eg.link_rules', [{
      id: '11111111-1111-4111-8111-111111111111',
      pattern: 'work.xenon.test',
      eg_profile_id: egProfileId(dir, WORK),
      enabled: true,
    }]);

    // Session 2: the home profile is in front; the link arrives from outside.
    context = await launch(dir, ['--profile-directory=Default']);
    // Why first and with no profile switch: a rule that matches too much would take it to 'work'.
    const plain = await openAndWait(context, dir, other());
    await expect(plain.locator('#who')).toHaveText('home');
    const link = await openAndWait(context, dir, ruled());
    await expect(link.locator('#who')).toHaveText('work');
    await context.close();
  } finally {
    await server?.close();
    removeUserDataDir(dir);
  }
});

// Why CI only: the importer reads Chrome's real folder, which no switch can move. On a PC that has
// one (the owner's), this test never runs and never looks inside it. Writing there also needs the
// explicit EG_E2E_ALLOW_APPDATA=1.
const chromeData = path.join(process.env.LOCALAPPDATA ?? '', 'Google', 'Chrome', 'User Data');
const disposable = process.env.CI === 'true' && process.env.EG_E2E_ALLOW_APPDATA === '1'
  && !!process.env.LOCALAPPDATA && !fs.existsSync(chromeData);

const SOURCES = [
  { dir: 'Default', name: 'Import One' },
  { dir: 'Profile 1', name: 'Import Two' },
  { dir: 'Profile 2', name: 'Import Three' },
];

// A minimal Chrome user-data folder: the profile list and one bookmark per profile.
function writeChromeProfiles(root: string): void {
  const infoCache: Record<string, unknown> = {};
  for (const source of SOURCES) {
    infoCache[source.dir] = { name: source.name };
    const profile = path.join(root, source.dir);
    fs.mkdirSync(profile, { recursive: true });
    fs.writeFileSync(path.join(profile, 'Preferences'), JSON.stringify({ profile: { name: source.name } }));
    const folder = (name: string, children: unknown[], id: string) =>
      ({ type: 'folder', name, id, children });
    fs.writeFileSync(path.join(profile, 'Bookmarks'), JSON.stringify({
      version: 1,
      roots: {
        bookmark_bar: folder('Bookmarks bar', [
          { type: 'url', id: '5', name: `mark ${source.name}`, url: 'http://site.xenon.test/' },
        ], '1'),
        other: folder('Other bookmarks', [], '2'),
        synced: folder('Mobile bookmarks', [], '3'),
      },
    }));
  }
  fs.writeFileSync(path.join(root, 'Local State'), JSON.stringify({ profile: { info_cache: infoCache } }));
}

test('import: all three Chrome profiles become Xenon profiles', async () => {
  test.skip(!disposable, 'needs EG_E2E_ALLOW_APPDATA=1 on a CI runner with no Chrome user data');
  const dir = newUserDataDir();
  try {
    writeChromeProfiles(chromeData);
    const context = await launch(dir);
    const page: Page = context.pages()[0] ?? (await context.newPage());
    await page.goto('chrome://eg-welcome');
    for (const source of SOURCES) await expect(page.getByText(source.name)).toBeVisible();
    await page.getByRole('button', { name: NAMES.welcomeImport }).click();
    const names = () => Object.values<any>(localState(dir).profile?.info_cache ?? {}).map((p) => p.name);
    await expect.poll(names, { timeout: 90_000 }).toEqual(expect.arrayContaining(SOURCES.map((s) => s.name)));
    await context.close();
  } finally {
    // Safe: `disposable` proved the folder did not exist before this test made it.
    fs.rmSync(chromeData, { recursive: true, force: true });
    removeUserDataDir(dir);
  }
});
