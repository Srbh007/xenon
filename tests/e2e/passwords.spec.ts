// Purpose: P2-18, passwords: save from a sign-in form, fill on account select, OS re-auth before
// show and export (F21, F24-F27). Windows Hello itself is never answered by a test: the checks prove
// that nothing is revealed while it is asking; the owner checks the PIN step by hand.
import { test, expect, type BrowserContext, type Page } from '@playwright/test';
import { randomBytes } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import * as fs from 'node:fs';
import * as path from 'node:path';
import { launch, native, newUserDataDir, removeUserDataDir } from './helpers/xenon';
import { startServer, type TestServer } from './helpers/server';

const USER = 'e2e-user';
// Why random: a fixed test password would look like a leaked secret to the audit.
const PASSWORD = `Pw-${randomBytes(9).toString('base64url')}`;

// True once Windows' credential prompt process has started since `since` (ms since 1970).
function promptStartedSince(since: number): boolean {
  const script = 'Get-Process CredentialUIBroker -ErrorAction SilentlyContinue | ' +
    'ForEach-Object { ([DateTimeOffset]$_.StartTime).ToUnixTimeMilliseconds() }';
  const out = execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', script],
    { encoding: 'utf8' });
  return out.split(/\s+/).filter(Boolean).some((started) => Number(started) >= since);
}

test.describe.serial('passwords', () => {
  let dir: string;
  let server: TestServer;
  let context: BrowserContext;
  let page: Page;

  test.beforeAll(async () => {
    server = await startServer();
    dir = newUserDataDir();
    context = await launch(dir);
    page = context.pages()[0] ?? (await context.newPage());
  });

  test.afterAll(async () => {
    await context?.close();
    await server?.close();
    if (dir) removeUserDataDir(dir);
  });

  const loginUrl = () => server.url('site.xenon.test', '/login');

  test('save: the prompt saves the login', async () => {
    await page.goto(loginUrl());
    await page.locator('#user').fill(USER);
    await page.locator('#pass').pressSequentially(PASSWORD);
    await page.getByRole('button', { name: 'Sign in' }).click();
    await page.waitForURL(/\/done$/);
    native(dir, 'click', 'Save');
    await page.goto('chrome://password-manager/passwords');
    await expect(page.getByText('site.xenon.test').first()).toBeVisible();
  });

  test('fill: only after the account is picked', async () => {
    await page.goto(loginUrl());
    // Why: eg default is fill on account select, so nothing is filled by itself.
    await page.waitForTimeout(2000);
    await expect(page.locator('#pass')).toHaveValue('');
    await page.locator('#user').click();
    // Why: the dropdown ignores keys for its first moment on screen.
    await page.waitForTimeout(1000);
    await page.keyboard.press('ArrowDown');
    await page.keyboard.press('Enter');
    await expect(page.locator('#user')).toHaveValue(USER);
    // The password stays in the page's suggestion state until a user gesture; submit reads it.
    await page.locator('#user').press('Tab');
    await expect(page.locator('#pass')).toHaveValue(PASSWORD);
  });

  test('re-auth: opening a saved login does not show the password', async () => {
    await page.goto('chrome://password-manager/passwords');
    const clicked = Date.now() - 1000;
    await page.getByText('site.xenon.test').first().click();
    // Held behind re-auth: Windows is asking, and the details view has not opened.
    await expect.poll(() => promptStartedSince(clicked), { message: 'Windows asks to verify' }).toBe(true);
    await page.waitForTimeout(3000);
    await expect(page).toHaveURL(/^chrome:\/\/password-manager\/passwords\/?$/);
    await expect(page.locator('password-details-section')).toBeHidden();
    await expect(page.getByText(PASSWORD)).toHaveCount(0);
    // Why every type: a masked input still holds its value.
    for (const input of await page.locator('input, textarea').all()) {
      expect(await input.evaluate((el) => (el as HTMLInputElement).value)).not.toContain(PASSWORD);
    }
  });

  test('re-auth: export writes no file without it', async () => {
    let downloads = 0;
    // Why a new tab: the re-auth prompt of the last test belongs to the old one.
    const settings = await context.newPage();
    settings.on('download', () => downloads++);
    await settings.goto('chrome://password-manager/settings');
    await settings.getByRole('button', { name: /download file|export/i }).click();
    await settings.waitForTimeout(3000);
    expect(downloads).toBe(0);
    const csv = fs.readdirSync(dir, { recursive: true }).filter((f) => String(f).endsWith('.csv'));
    expect(csv.map((f) => path.basename(String(f)))).toEqual([]);
    await settings.close();
  });
});
