// Purpose: P2-18, live theme change: a choice in Settings > EG restyles an already open EG page
// without reload or restart (design.md section 1).
import { test, expect, type Page } from '@playwright/test';
import { launch, newUserDataDir, removeUserDataDir, setLocalStatePref, localState } from './helpers/xenon';
import { NAMES } from './helpers/pages';

const cssVar = (page: Page, name: string) =>
  page.evaluate((n) => getComputedStyle(document.documentElement).getPropertyValue(n).trim(), name);

test('mode and accent change open pages at once', async () => {
  const dir = newUserDataDir();
  setLocalStatePref(dir, 'eg.theme.mode', 'light');
  try {
    const context = await launch(dir);
    const open = context.pages()[0] ?? (await context.newPage());
    await open.goto('chrome://eg-profiles');
    const settings = await context.newPage();
    await settings.goto('chrome://settings/eg');
    // Why a marker: it is lost on reload, so it proves the page changed in place.
    await open.evaluate(() => ((window as any).egNotReloaded = true));

    const accent = await cssVar(open, '--eg-accent');
    await settings.getByLabel(NAMES.accent).first().evaluate((el) => {
      const input = el as HTMLInputElement;
      input.value = '#7b1fa2';
      input.dispatchEvent(new Event('input', { bubbles: true, composed: true }));
      input.dispatchEvent(new Event('change', { bubbles: true, composed: true }));
    });
    await expect.poll(() => cssVar(open, '--eg-accent')).not.toBe(accent);

    await settings.getByLabel(NAMES.mode).first().selectOption('dark');
    await expect(open.locator('html')).toHaveAttribute('data-eg-mode', 'dark');
    expect(await open.evaluate(() => (window as any).egNotReloaded)).toBe(true);

    await context.close();
    expect(localState(dir).eg?.theme?.mode).toBe('dark');
  } finally {
    removeUserDataDir(dir);
  }
});
