// The installer page in a real browser, against a simulated bridge: Web
// Serial is a fake port (fake_serial.mjs) leading to the simulated STM32
// bootloader, and the firmware release is a test image served in place of
// firmware/. Covers what the Node tests can't: app.js and webserial.js.
import { createHash } from 'node:crypto';

import { expect, test } from '@playwright/test';

import { decodeSettings, SETTINGS_ADDRESS } from '../js/settings.js';

const FLASH_BASE = 0x08000000;
const APP = 0x08008000;

const hex = (bytes) => Buffer.from(bytes).toString('hex');

// A release image: bootloader vector table, then the application at 0x8000
// with its descriptor right after its vector table.
function releaseImage(version = [0, 3, 0]) {
  const img = Buffer.alloc(0x8000 + 0x400, 0xff);
  for (let i = 8; i < 0x200; i++) img[i] = (i * 7) & 0xff;  // "bootloader code"
  img.writeUInt32LE(0x20007700, 0);
  img.writeUInt32LE(FLASH_BASE + 0xc1, 4);
  img.writeUInt32LE(0x20007700, 0x8000);
  img.writeUInt32LE(APP + 0xc1, 0x8004);
  img.set(descriptor(version), 0x80c0);
  for (let i = 0x8110; i < img.length; i++) img[i] = (i * 13) & 0xff;  // "application code"
  return img;
}

function descriptor(version) {
  const d = Buffer.alloc(80);
  d.write('PWAppDsc', 0, 'latin1');
  d[8] = 1;
  d[9] = 1;
  Buffer.from(version).copy(d, 12);
  d.writeUInt32LE(0x46ce9092, 16);
  d.writeUInt32LE(0x53544d50, 28);
  d.write('com.punderworks.droidcanbridge', 32, 'latin1');
  return d;
}

const IMAGE = releaseImage();
const sha256 = (b) => createHash('sha256').update(b).digest('hex');

// Serves a release (or none) where the page looks for firmware/.
async function serveRelease(page, { manifest, image = IMAGE } = {}) {
  const m = manifest || { version: '0.3.0', tag: 'v0.3.0', release_url: '', file: '0.3.0/firmware.bin', size: image.length, sha256: sha256(image) };
  await page.route('**/firmware/manifest.json', (r) => r.fulfill({ json: m }));
  await page.route('**/firmware/0.3.0/firmware.bin', (r) => r.fulfill({ body: image, contentType: 'application/octet-stream' }));
}

// Gives the page a Web Serial whose one port is the simulated bridge.
async function withBridge(page, options = {}) {
  await page.addInitScript((opts) => {
    Object.defineProperty(navigator, 'serial', {
      value: {
        async requestPort() {
          const { FakePort } = await import('/e2e/fake_serial.mjs');
          window.__port = new FakePort(opts);
          return window.__port;
        },
      },
    });
  }, options);
}

const chip = (page, fn, arg) => page.evaluate(([f, a]) => new Function('port', 'arg', `return (${f})(port, arg)`)(window.__port, a), [fn.toString(), arg]);
const flashBytes = (page, address, length) => chip(page, (port, [a, n]) => Array.from(port.chip.flash.subarray(a - 0x08000000, a - 0x08000000 + n)), [address, length]);

async function connect(page) {
  await page.getByRole('button', { name: 'Connect' }).click();
  await expect(page.locator('#status')).toHaveText('Connected. You can release BOOT.');
}

test('without Web Serial the page says to use Chrome or Edge', async ({ page }) => {
  await serveRelease(page);
  await page.addInitScript(() => { delete Navigator.prototype.serial; });  // as in Safari or Firefox
  await page.goto('/index.html');
  await expect(page.locator('#unsupported')).toBeVisible();
  await expect(page.getByRole('button', { name: 'Connect' })).toBeDisabled();
});

test('a blank bridge connects and installs firmware with its settings', async ({ page }) => {
  await serveRelease(page);
  await withBridge(page);
  await page.goto('/index.html');
  await expect(page.locator('#unsupported')).toBeHidden();
  await expect(page.locator('#firmware-info')).toContainText('Firmware 0.3.0');
  await connect(page);

  // Opened as the bootloader wants it, and reset with DTR.
  const port = await chip(page, (p) => ({ opened: p.opened, signals: p.signals }));
  expect(port.opened).toMatchObject({ baudRate: 57600, parity: 'even', dataBits: 8, stopBits: 1 });
  expect(port.signals).toEqual([{ dataTerminalReady: false, requestToSend: false }, { dataTerminalReady: true }]);
  await expect(page.locator('#board-chip')).toHaveText('STM32C092, bootloader 3.1');
  await expect(page.locator('#board-firmware')).toHaveText('No firmware installed.');
  await expect(page.locator('#board-boot')).toContainText('not yet enabled');
  await expect(page.locator('#board-settings')).toHaveText('not configured');

  await page.getByLabel('Node ID').fill('75');
  await page.getByLabel('Connected device').selectOption({ label: 'HCR Vocalizer' });
  await expect(page.locator('#custom-uart')).toBeHidden();
  await expect(page.locator('#profile-hint')).toContainText('9600 8N1');
  await page.getByLabel('Label').fill('body-vocalizer');
  await page.getByRole('button', { name: 'Install firmware 0.3.0' }).click();
  await expect(page.locator('#status')).toHaveText('Done. The bridge is running as node 75 ("body-vocalizer").', { timeout: 20000 });

  expect(sha256(Buffer.from(await flashBytes(page, FLASH_BASE, IMAGE.length)))).toBe(sha256(IMAGE));
  const saved = decodeSettings(Uint8Array.from(await flashBytes(page, SETTINGS_ADDRESS, 52)));
  expect(saved).toEqual({ status: 'ok', config: { nodeId: 75, profile: 4, baud: 9600, format: 0, label: 'body-vocalizer' } });
  expect(await chip(page, (p) => p.chip.started)).toBe(FLASH_BASE);
  expect(await chip(page, (p) => p.closed)).toBe(true);
  await expect(page.getByRole('button', { name: 'Connect' })).toBeVisible();
});

test('a configured bridge shows its firmware and settings, and updates', async ({ page }) => {
  await serveRelease(page);
  const old = releaseImage([0, 2, 5]);
  await withBridge(page, {
    flash: [[FLASH_BASE, hex(old)]],
    settings: { nodeId: 81, profile: 2, baud: 2400, format: 0, label: 'dome-psi' },
    chip: { optr: 0x1effeeaa },  // nBOOT_SEL already cleared
  });
  await page.goto('/index.html');
  await connect(page);
  await expect(page.locator('#board-firmware')).toHaveText('Firmware 0.2.5 (46ce9092) with the CAN bootloader. 0.3.0 is available.');
  await expect(page.locator('#board-boot')).toContainText('works');
  await expect(page.locator('#board-settings')).toContainText('node 81, PSI Pro, "dome-psi"');
  await expect(page.getByLabel('Node ID')).toHaveValue('81');
  await expect(page.getByLabel('Connected device')).toHaveValue('2');
  await expect(page.getByLabel('Label')).toHaveValue('dome-psi');
  await page.getByRole('button', { name: 'Update to 0.3.0' }).click();
  await expect(page.locator('#status')).toContainText('Done. The bridge is running as node 81', { timeout: 20000 });
  expect(sha256(Buffer.from(await flashBytes(page, FLASH_BASE, IMAGE.length)))).toBe(sha256(IMAGE));
});

test('settings alone on a bridge without firmware are saved, and it says so', async ({ page }) => {
  await serveRelease(page);
  await withBridge(page);
  await page.goto('/index.html');
  await connect(page);
  await page.getByLabel('Connected device').selectOption({ label: 'Custom' });
  await expect(page.locator('#custom-uart')).toBeVisible();
  await page.getByLabel('Baud rate').fill('115200');
  await page.getByLabel('Format').selectOption({ label: '8E1' });
  await page.getByRole('button', { name: 'Save settings only' }).click();
  await expect(page.locator('#status')).toContainText('This bridge has no firmware yet');
  const saved = decodeSettings(Uint8Array.from(await flashBytes(page, SETTINGS_ADDRESS, 52)));
  expect(saved.config).toMatchObject({ profile: 0, baud: 115200, format: 1 });
  expect(await chip(page, (p) => p.chip.started)).toBe(null);  // never ran erased flash
});

test('a bad label is caught before anything is written', async ({ page }) => {
  await serveRelease(page);
  await withBridge(page);
  await page.goto('/index.html');
  await connect(page);
  await page.getByLabel('Label').fill('café');
  await expect(page.locator('#form-error')).toContainText('plain ASCII');
  await page.getByRole('button', { name: 'Install firmware 0.3.0' }).click();
  expect(await chip(page, (p) => p.chip.log.length)).toBe(0);
});

test('a download that fails its checksum is never written', async ({ page }) => {
  const manifest = { version: '0.3.0', tag: 'v0.3.0', release_url: '', file: '0.3.0/firmware.bin', size: IMAGE.length, sha256: '0'.repeat(64) };
  await serveRelease(page, { manifest });
  await withBridge(page);
  await page.goto('/index.html');
  await connect(page);
  await page.getByRole('button', { name: 'Install firmware 0.3.0' }).click();
  await expect(page.locator('#status')).toContainText("doesn't match its checksum");
  expect(await chip(page, (p) => p.chip.log.length)).toBe(0);
});

test('a bridge that never answers is reported, and the port closed', async ({ page }) => {
  await serveRelease(page);
  await withBridge(page, { silent: true });
  await page.goto('/index.html');
  await page.getByRole('button', { name: 'Connect' }).click();
  await expect(page.locator('#status')).toContainText('No answer from the bootloader', { timeout: 10000 });
  expect(await chip(page, (p) => p.closed)).toBe(true);
  await expect(page.locator('#board')).toBeHidden();
});

test('with no release yet, settings can still be saved', async ({ page }) => {
  await serveRelease(page, { manifest: { version: null } });
  await withBridge(page);
  await page.goto('/index.html');
  await expect(page.locator('#firmware-info')).toContainText('No firmware release has been published yet');
  await connect(page);
  await expect(page.locator('#install')).toBeDisabled();
  await expect(page.getByRole('button', { name: 'Save settings only' })).toBeEnabled();
});
