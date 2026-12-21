// Browser tests of the installer page (e2e/): the real page in Chromium,
// with a fake Web Serial port wired to the simulated STM32 bootloader of
// test/fake_bootloader.mjs.
import { defineConfig } from '@playwright/test';

export default defineConfig({
  testDir: 'e2e',
  testMatch: '*.spec.mjs',
  timeout: 30000,
  forbidOnly: !!process.env.CI,
  reporter: process.env.CI ? [['list'], ['html', { open: 'never' }]] : 'list',
  use: { baseURL: 'http://127.0.0.1:4173', browserName: 'chromium' },
  webServer: { command: 'node e2e/serve.mjs', url: 'http://127.0.0.1:4173/index.html', reuseExistingServer: !process.env.CI },
});
