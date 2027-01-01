// Purpose: Playwright setup for the Xenon end-to-end specs. No browser is downloaded: every spec
// launches the built Xenon named by EG_EXE (helpers/xenon.ts). Listing needs no browser.
import { defineConfig } from '@playwright/test';

export default defineConfig({
  testDir: '.',
  outputDir: './test-results',
  // Why 1: one browser window set at a time; native dialogs and window capture need the screen.
  workers: 1,
  fullyParallel: false,
  retries: 0,
  timeout: 120_000,
  expect: { timeout: 15_000 },
  reporter: [['list']],
  projects: [
    { name: 'features', testMatch: /(passwords|profiles|theme)\.spec\.ts$/ },
    { name: 'a11y', testMatch: /a11y\.spec\.ts$/ },
    { name: 'screens', testMatch: /screens\.spec\.ts$/ },
    // Why long: 50 profiles are created, uploaded and restored.
    { name: 'sync', testMatch: /sync-restore\.spec\.ts$/, timeout: 45 * 60_000 },
  ],
});
