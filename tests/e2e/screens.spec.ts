// Purpose: audit 6 (P2-19): pictures for the design reviewer. Every EG page at 800, 1280 and
// 1920 px and at 200% zoom, light and dark, plus the toolbar with three profile colours.
// Files go to audits/screens/ (EG_SCREENS_DIR overrides it).
import { test, expect } from '@playwright/test';
import * as fs from 'node:fs';
import * as path from 'node:path';
import {
  E2E_DIR, egProfileId, launch, native, newUserDataDir, openAndWait, removeUserDataDir,
  setLocalStatePref,
} from './helpers/xenon';
import { startServer } from './helpers/server';
import { EG_PAGES, pageName } from './helpers/pages';

const OUT = process.env.EG_SCREENS_DIR ?? path.resolve(E2E_DIR, '..', '..', 'audits', 'screens');
const SIZES = [
  { name: '800', width: 800, height: 800 },
  { name: '1280', width: 1280, height: 800 },
  { name: '1920', width: 1920, height: 1080 },
  // Why half of 1280x800: 200% zoom leaves the page that many CSS pixels.
  { name: 'zoom200', width: 640, height: 400 },
];

for (const mode of ['light', 'dark']) {
  test(`pages ${mode}`, async () => {
    fs.mkdirSync(OUT, { recursive: true });
    const dir = newUserDataDir();
    setLocalStatePref(dir, 'eg.theme.mode', mode);
    try {
      const context = await launch(dir);
      const page = context.pages()[0] ?? (await context.newPage());
      for (const url of EG_PAGES) {
        for (const size of SIZES) {
          await page.setViewportSize(size);
          await page.goto(url);
          await page.waitForTimeout(800);
          await page.screenshot({ path: path.join(OUT, `${pageName(url)}-${mode}-${size.name}.png`) });
          // design.md rule 3: no sideways scroll.
          const overflow = await page.evaluate(
            () => document.documentElement.scrollWidth - document.documentElement.clientWidth);
          expect.soft(overflow, `${url} ${size.name}`).toBeLessThanOrEqual(0);
        }
      }
      await context.close();
    } finally {
      removeUserDataDir(dir);
    }
  });
}

test('toolbar with three profile colours', async () => {
  fs.mkdirSync(OUT, { recursive: true });
  const server = await startServer();
  const dir = newUserDataDir();
  const profiles = [['Default', '#0e7c66'], ['Profile 1', '#b3261e'], ['Profile 2', '#1a73e8']];
  try {
    let context = await launch(dir);
    for (const [profile] of profiles.slice(1)) {
      await openAndWait(context, dir, server.url('site.xenon.test', '/who'), profile);
    }
    await context.close();
    setLocalStatePref(dir, 'eg.profiles',
      Object.fromEntries(profiles.map(([p, color]) => [egProfileId(dir, p), { color }])));

    // Why one session per profile: the capture then has exactly one window to pick.
    for (const [profile, color] of profiles) {
      context = await launch(dir, [`--profile-directory=${profile}`]);
      await context.pages()[0]?.waitForTimeout(1500);
      native(dir, 'capture', path.join(OUT, `toolbar-${color.slice(1)}.png`));
      await context.close();
    }
  } finally {
    await server.close();
    removeUserDataDir(dir);
  }
});
