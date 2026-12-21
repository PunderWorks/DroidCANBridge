import { test } from 'node:test';
import assert from 'node:assert/strict';

import { ByteQueue, TimeoutError } from '../js/byte_queue.js';
import { NackError, Stm32Boot } from '../js/stm32boot.js';
import {
  FLASH_BASE, hasFirmware, identify, imageProblem, MAX_IMAGE_SIZE, PAGE_SIZE, readBootState, readSettings,
  SETTINGS_PAGE, sha256Hex, startFirmware, writeFirmware, writeSettings,
} from '../js/installer.js';
import { encodeSettings, SETTINGS_ADDRESS } from '../js/settings.js';
import { FakeBootloader } from './fake_bootloader.mjs';

// A plausible image: a vector table (stack top in RAM, Thumb reset vector
// inside the image), then pseudo-random bytes with an erased-looking gap.
function image(length = 5 * PAGE_SIZE + 300) {
  const img = new Uint8Array(length);
  let x = 12345;
  for (let i = 0; i < length; i++) { x = (x * 1103515245 + 12345) >>> 0; img[i] = x >>> 24; }
  img.fill(0xff, 3 * PAGE_SIZE, 3 * PAGE_SIZE + 512);
  const v = new DataView(img.buffer);
  v.setUint32(0, 0x20007800, true);
  v.setUint32(4, FLASH_BASE + 0xc1, true);
  return img;
}

function connected(options) {
  const chip = new FakeBootloader(options);
  return { chip, boot: new Stm32Boot(chip.transport) };
}

// ---- ByteQueue ------------------------------------------------------------------

test('byte queue returns exact counts across chunks', async () => {
  const q = new ByteQueue();
  q.push([1, 2]);
  q.push([3, 4, 5]);
  q.push([]);
  assert.deepEqual(await q.read(3, 10), Uint8Array.of(1, 2, 3));
  assert.equal(q.length, 2);
  setTimeout(() => q.push([6]), 5);
  assert.deepEqual(await q.read(3, 500), Uint8Array.of(4, 5, 6));
});

test('byte queue times out, clears and closes', async () => {
  const q = new ByteQueue();
  q.push([1]);
  await assert.rejects(q.read(2, 20), TimeoutError);
  q.clear();
  assert.equal(q.length, 0);
  setTimeout(() => q.push([9]), 5);
  assert.deepEqual(await q.read(1, Infinity), Uint8Array.of(9));
  setTimeout(() => q.close(), 5);
  await assert.rejects(q.read(1, 1000), /closed/);
});

// ---- Bootloader client ----------------------------------------------------------

test('identify syncs and checks the chip', async () => {
  const { boot } = connected();
  assert.deepEqual(await identify(boot), { version: '3.1', productId: 0x44d });
  await boot.sync();  // already synced: NACK counts as an answer
});

test('identify refuses another chip', async () => {
  const { boot } = connected({ productId: 0x466 });
  await assert.rejects(identify(boot), /isn't a DroidCANBridge.*0x466/);
});

test('a silent port is reported', async () => {
  const { chip, boot } = connected();
  chip.silent = true;
  await assert.rejects(boot.sync(2), /No answer from the bootloader/);
});

test('a refused command is a NackError', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  chip.refuse.add(0x11);
  await assert.rejects(boot.readMemory(FLASH_BASE, 4), NackError);
});

test('read and write stay in their limits', async () => {
  const { boot } = connected();
  await boot.sync();
  await assert.rejects(boot.readMemory(FLASH_BASE, 0), RangeError);
  await assert.rejects(boot.readMemory(FLASH_BASE, 257), RangeError);
  await assert.rejects(boot.writeMemory(FLASH_BASE, new Uint8Array(12)), RangeError);
  await assert.rejects(boot.writeMemory(FLASH_BASE, new Uint8Array(264)), RangeError);
});

test('erase uses the legacy command when that is all there is', async () => {
  const { chip, boot } = connected({ commands: [0x00, 0x02, 0x11, 0x21, 0x31, 0x43] });
  await boot.sync();
  chip.flash.fill(0, 0, 3 * PAGE_SIZE);
  await boot.erasePages([0, 2]);
  assert.equal(chip.flash[0], 0xff);
  assert.equal(chip.flash[PAGE_SIZE], 0);
  assert.equal(chip.flash[2 * PAGE_SIZE], 0xff);
});

test('erase needs an erase command', async () => {
  const { boot } = connected({ commands: [0x00, 0x02, 0x11] });
  await boot.sync();
  await assert.rejects(boot.erasePages([1]), /no erase command/);
});

test('erasing many pages splits the command', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  await boot.erasePages(Array.from({ length: 70 }, (_, i) => i));
  assert.equal(chip.log.filter((e) => e[0] === 'erase').length, 70);
});

// ---- Boot state and settings -----------------------------------------------------

test('boot state comes from the option bytes', async () => {
  let { boot } = connected({ optr: 0x1fffeeaa });  // factory: nBOOT_SEL set
  await boot.sync();
  assert.deepEqual(await readBootState(boot), { bootFromPin: false, protected: false });
  ({ boot } = connected({ optr: 0x1fffeeaa & ~(1 << 24) }));
  await boot.sync();
  assert.deepEqual(await readBootState(boot), { bootFromPin: true, protected: false });
  ({ boot } = connected({ optr: 0x1fffeebb }));
  await boot.sync();
  assert.equal((await readBootState(boot)).protected, true);
});

test('unreadable option bytes give no boot state', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  chip.refuse.add(0x11);
  assert.equal(await readBootState(boot), null);
});

test('settings round-trip through the settings page', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  assert.equal((await readSettings(boot)).status, 'not configured');
  const config = { nodeId: 73, profile: 4, baud: 9600, format: 0, label: 'body-vocalizer' };
  await writeSettings(boot, config);
  assert.deepEqual(await readSettings(boot), { status: 'ok', config });
  // Rewriting needs the erase: real flash can't set bits back.
  await writeSettings(boot, { ...config, nodeId: 74 });
  assert.equal((await readSettings(boot)).config.nodeId, 74);
  assert.deepEqual(chip.log.filter((e) => e[0] === 'erase').map((e) => e[1]), [SETTINGS_PAGE, SETTINGS_PAGE]);
  assert.ok(chip.flash.subarray(0, SETTINGS_ADDRESS - FLASH_BASE).every((b) => b === 0xff), 'firmware untouched');
});

test('bad settings are refused before anything is erased', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  await assert.rejects(writeSettings(boot, { nodeId: 12, profile: 0, baud: 9600, format: 0, label: '' }), /Node ID/);
  assert.equal(chip.log.length, 0);
});

// ---- Firmware -------------------------------------------------------------------

test('firmware is written, verified, and started', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  const img = image();
  const progress = [];
  await writeFirmware(boot, img, (done, total) => progress.push([done, total]));
  assert.deepEqual(chip.flash.subarray(0, img.length), img);
  assert.ok(chip.flash.subarray(img.length, 6 * PAGE_SIZE).every((b) => b === 0xff));
  assert.deepEqual(progress[progress.length - 1], [2 * Math.ceil(img.length / 8) * 8, 2 * Math.ceil(img.length / 8) * 8]);
  assert.ok(progress.every(([d], i) => i === 0 || d >= progress[i - 1][0]));
  await startFirmware(boot);
  assert.equal(chip.started, FLASH_BASE);
});

test('the vector table is erased first and written last', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  await writeFirmware(boot, image());
  assert.deepEqual(chip.log[0], ['erase', 0]);
  const writes = chip.log.filter((e) => e[0] === 'write');
  const firstPage = writes.filter(([, a]) => a < FLASH_BASE + PAGE_SIZE);
  assert.equal(firstPage.length, PAGE_SIZE / 256);
  assert.deepEqual(writes.slice(-firstPage.length), firstPage);
});

test('an interrupted install leaves the chip starting in the bootloader', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  chip.flash.set(image(), 0);  // an older firmware was there
  chip.failAfterWrites = 10;
  await assert.rejects(writeFirmware(boot, image()), /closed/);
  assert.ok(chip.looksEmpty);
});

test('erased chunks are skipped and the settings page is kept', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  const settings = encodeSettings({ nodeId: 80, profile: 1, baud: 9600, format: 0, label: 'dome' });
  chip.flash.set(settings, SETTINGS_ADDRESS - FLASH_BASE);
  await writeFirmware(boot, image());
  const written = chip.log.filter((e) => e[0] === 'write').map(([, a]) => a - FLASH_BASE);
  assert.ok(!written.includes(3 * PAGE_SIZE) && !written.includes(3 * PAGE_SIZE + 256));
  assert.ok(!chip.log.some((e) => e[0] === 'erase' && e[1] === SETTINGS_PAGE));
  assert.equal((await readSettings(boot)).config.label, 'dome');
});

test('a write that does not stick fails verification', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  const real = chip._command.bind(chip);
  chip._command = async (code) => {
    await real(code);
    const last = chip.log[chip.log.length - 1];
    if (code === 0x31 && last[1] === FLASH_BASE + PAGE_SIZE) chip.flash[PAGE_SIZE + 5] ^= 0x01;  // a weak bit
  };
  await assert.rejects(writeFirmware(boot, image()), /Verify failed: firmware differs at 0x8000805/);
  assert.ok(chip.looksEmpty);
});

test('images that are not DroidCANBridge firmware are refused', async () => {
  assert.equal(imageProblem(image()), null);
  assert.match(imageProblem(new Uint8Array(0)), /empty/);
  assert.match(imageProblem(new Uint8Array(4)), /too short/);
  assert.match(imageProblem(new Uint8Array(MAX_IMAGE_SIZE + 1)), /at most 260096/);
  const badSp = image();
  new DataView(badSp.buffer).setUint32(0, 0x08000000, true);
  assert.match(imageProblem(badSp), /stack pointer/);
  const armReset = image();
  new DataView(armReset.buffer).setUint32(4, FLASH_BASE + 0xc0, true);  // not Thumb
  assert.match(imageProblem(armReset), /reset vector/);
  const outside = image(1024);
  new DataView(outside.buffer).setUint32(4, FLASH_BASE + 0x1001, true);
  assert.match(imageProblem(outside), /reset vector/);
  const { chip, boot } = connected();
  await boot.sync();
  await assert.rejects(writeFirmware(boot, badSp), /stack pointer/);
  assert.equal(chip.log.length, 0);
});

test('an image of odd length is padded to a double-word', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  const img = image(PAGE_SIZE + 3);
  await writeFirmware(boot, img);
  assert.deepEqual(chip.flash.subarray(0, img.length), img);
});

test('firmware is only found once its vector table is in', async () => {
  const { chip, boot } = connected();
  await boot.sync();
  assert.equal(await hasFirmware(boot), false);
  chip.flash.set(image(), 0);
  assert.equal(await hasFirmware(boot), true);
  chip.failAfterWrites = 3;
  await assert.rejects(writeFirmware(boot, image()));
  assert.ok(chip.looksEmpty);  // interrupted: the old firmware's vector table is gone too
});

test('sha256 is lowercase hex', async () => {
  assert.equal(await sha256Hex(new TextEncoder().encode('abc')),
    'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
});
