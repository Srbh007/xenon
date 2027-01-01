// Purpose: audit 4 (P2-19): axe on every chrome://eg-* page in light and dark, contrast on three
// sample accents, and the page budgets of performance.md section 1.5.
import { test, expect, type Page } from '@playwright/test';
import AxeBuilder from '@axe-core/playwright';
import { launch, newUserDataDir, removeUserDataDir, setLocalStatePref, setProfilePref } from './helpers/xenon';
import { EG_PAGES, pageName } from './helpers/pages';

const ACCENTS = ['#0e7c66', '#b3261e', '#f2c200'];

async function withPage(mode: string, accent: string | null, run: (page: Page) => Promise<void>) {
  const dir = newUserDataDir();
  setLocalStatePref(dir, 'eg.theme.mode', mode);
  if (accent) setProfilePref(dir, 'eg.theme.accent', accent);
  try {
    const context = await launch(dir);
    await run(context.pages()[0] ?? (await context.newPage()));
    await context.close();
  } finally {
    removeUserDataDir(dir);
  }
}

// Returns "rule: element" for each serious or critical finding.
async function findings(page: Page, url: string, rules?: string[]): Promise<string[]> {
  await page.goto(url);
  await page.waitForLoadState('load');
  await page.waitForTimeout(1000);
  // Why legacy mode: axe otherwise opens an about:blank helper tab, which WebUI does not need.
  const axe = new AxeBuilder({ page }).setLegacyMode(true);
  if (rules) axe.withRules(rules);
  const result = await axe.analyze();
  return result.violations
    .filter((v) => v.impact === 'serious' || v.impact === 'critical')
    .flatMap((v) => v.nodes.map((n) => `${v.id}: ${JSON.stringify(n.target)}`))
    // Why: on Settings only our section is ours; the rest is Chromium's own page.
    .filter((line) => !url.startsWith('chrome://settings') || /eg-/.test(line));
}

for (const url of EG_PAGES) {
  for (const mode of ['light', 'dark']) {
    test(`axe ${pageName(url)} ${mode}`, async () => {
      await withPage(mode, null, async (page) => {
        expect(await findings(page, url)).toEqual([]);
        // Why: an error page has no findings either; the page must really be there.
        expect(await page.locator('body *').count()).toBeGreaterThan(1);
        await expect(page.getByText(/ERR_INVALID_URL|can.t be reached/i)).toHaveCount(0);
      });
    });
  }

  test(`budget ${pageName(url)}`, async () => {
    test.skip(url.startsWith('chrome://settings'), 'Settings is a Chromium page');
    await withPage('light', null, async (page) => {
      await page.goto(url);
      await page.waitForTimeout(1000);
      const seen = await page.evaluate(() => ({
        paint: performance.getEntriesByName('first-contentful-paint')[0]?.startTime ?? -1,
        js: (performance.getEntriesByType('resource') as PerformanceResourceTiming[])
          .filter((r) => r.name.endsWith('.js'))
          .reduce((sum, r) => sum + r.decodedBodySize, 0),
      }));
      expect(seen.paint, 'first paint measured').toBeGreaterThan(0);
      expect(seen.paint).toBeLessThanOrEqual(300);
      expect(seen.js).toBeLessThanOrEqual(150 * 1024);
    });
  });
}

for (const accent of ACCENTS) {
  test(`contrast with accent ${accent}`, async () => {
    await withPage('light', accent, async (page) => {
      for (const url of EG_PAGES) expect(await findings(page, url, ['color-contrast']), url).toEqual([]);
    });
  });
}
