// installer.js: what the installer does to a bridge through its ROM
// bootloader (stm32boot.js): identify it, read and write its settings page,
// and write the firmware so that an interrupted install never leaves a board
// the FTDI header can't reach.
//
// A factory-fresh STM32C092 ignores the BOOT0 pin (option bit nBOOT_SEL = 1)
// and reaches the bootloader only while its flash is empty: the chip checks
// the first word of flash at reset (RM0490 §3.1.4). The firmware's CAN
// bootloader (the image's first 32 KB) clears nBOOT_SEL on its first start
// (src/bootloader/main.cpp, src/hw/boot_select.cpp), and from then
// on holding SW_BOOT through a reset always reaches the bootloader. So the
// installer never writes option bytes (a mistake there could lock the chip);
// it only reads them to show the state. Until the firmware has run once, the
// empty-flash check is the only way back, so the image's first page (the
// vector table, whose first word that check reads) is erased first and
// written last, after everything else has been written and verified.

import { decodeSettings, encodeSettings, SETTINGS_ADDRESS, SETTINGS_SIZE } from './settings.js';
import { MAX_TRANSFER } from './stm32boot.js';

export const FLASH_BASE = 0x08000000;
export const PAGE_SIZE = 2048;
export const SETTINGS_PAGE = (SETTINGS_ADDRESS - FLASH_BASE) / PAGE_SIZE;  // 127
export const MAX_IMAGE_SIZE = SETTINGS_ADDRESS - FLASH_BASE;              // 260096, as the linker script
export const PRODUCT_ID = 0x44d;                                          // STM32C091/C092 (AN2606)
export const OPTION_BYTES_ADDRESS = 0x1fff7800;                           // FLASH_OPTR
const RAM_BASE = 0x20000000;
const RAM_SIZE = 30 * 1024;
const OPTR_NBOOT_SEL = 1 << 24;
const OPTR_RDP_MASK = 0xff;
const RDP_LEVEL_0 = 0xaa;

// Syncs and checks that this is a DroidCANBridge's STM32C092.
// Returns { version: '3.1', productId }.
export async function identify(boot) {
  await boot.sync();
  const { version } = await boot.get();
  const productId = await boot.getId();
  if (productId !== PRODUCT_ID) {
    throw new Error(`This isn't a DroidCANBridge: product ID 0x${productId.toString(16)}, expected 0x44d (STM32C092).`);
  }
  return { version: `${version >> 4}.${version & 0xf}`, productId };
}

// { bootFromPin, protected } from the option bytes, or null if they can't be read.
export async function readBootState(boot) {
  try {
    const b = await boot.readMemory(OPTION_BYTES_ADDRESS, 4);
    const optr = (b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24)) >>> 0;
    return { bootFromPin: (optr & OPTR_NBOOT_SEL) === 0, protected: (optr & OPTR_RDP_MASK) !== RDP_LEVEL_0 };
  } catch (_) {
    return null;
  }
}

// { status, config }, as decodeSettings().
export async function readSettings(boot) {
  return decodeSettings(await boot.readMemory(SETTINGS_ADDRESS, SETTINGS_SIZE));
}

async function verify(boot, address, expected, what) {
  for (let off = 0; off < expected.length; off += MAX_TRANSFER) {
    const want = expected.subarray(off, off + MAX_TRANSFER);
    const got = await boot.readMemory(address + off, want.length);
    for (let i = 0; i < want.length; i++) {
      if (got[i] !== want[i]) {
        throw new Error(`Verify failed: ${what} differs at 0x${(address + off + i).toString(16)}`);
      }
    }
  }
}

// Erases the settings page and writes `config` to it, then reads it back.
export async function writeSettings(boot, config) {
  const record = encodeSettings(config);
  await boot.erasePages([SETTINGS_PAGE]);
  await boot.writeMemory(SETTINGS_ADDRESS, record);
  await verify(boot, SETTINGS_ADDRESS, record, 'settings');
}

// Why `image` isn't a DroidCANBridge firmware image we can write, or null.
export function imageProblem(image) {
  if (!image.length) return 'The firmware image is empty.';
  if (image.length > MAX_IMAGE_SIZE) return `The firmware image is ${image.length} bytes; at most ${MAX_IMAGE_SIZE} fit.`;
  if (image.length < 8) return 'The firmware image is too short to have a vector table.';
  const v = new DataView(image.buffer, image.byteOffset, image.byteLength);
  const sp = v.getUint32(0, true);
  const reset = v.getUint32(4, true);
  if (sp < RAM_BASE || sp > RAM_BASE + RAM_SIZE) return 'The firmware image has no STM32 vector table (bad stack pointer).';
  if (!(reset & 1) || reset < FLASH_BASE || reset >= FLASH_BASE + image.length) {
    return 'The firmware image has no STM32 vector table (bad reset vector).';
  }
  return null;
}

// Writes `image` at the start of flash. onProgress(done, total) is called
// as bytes are written and verified. The settings page is left alone.
export async function writeFirmware(boot, image, onProgress = () => {}) {
  const problem = imageProblem(image);
  if (problem) throw new Error(problem);
  const padded = new Uint8Array(Math.ceil(image.length / 8) * 8).fill(0xff);
  padded.set(image);
  const pageCount = Math.ceil(padded.length / PAGE_SIZE);
  const pages = Array.from({ length: pageCount }, (_, i) => i);
  const total = 2 * padded.length;
  let done = 0;
  const step = (n) => { done += n; onProgress(done, total); };

  // Page 0 first, so from here on the chip looks empty at reset.
  await boot.erasePages(pages);

  const writeRange = async (from, to) => {
    for (let off = from; off < to; off += MAX_TRANSFER) {
      const chunk = padded.subarray(off, Math.min(off + MAX_TRANSFER, to));
      if (chunk.some((b) => b !== 0xff)) await boot.writeMemory(FLASH_BASE + off, chunk);
      step(chunk.length);
    }
  };
  const verifyRange = async (from, to) => {
    await verify(boot, FLASH_BASE + from, padded.subarray(from, to), 'firmware');
    step(to - from);
  };

  const firstPageEnd = Math.min(PAGE_SIZE, padded.length);
  await writeRange(firstPageEnd, padded.length);
  await verifyRange(firstPageEnd, padded.length);
  // Last: the vector table. Once this is in, the chip boots the firmware.
  await writeRange(0, firstPageEnd);
  await verifyRange(0, firstPageEnd);
}

// True if flash holds a firmware's vector table (its first word written).
// Without one, GO would run erased flash: install the firmware first.
export async function hasFirmware(boot) {
  const head = await boot.readMemory(FLASH_BASE, 8);
  return imageProblem(head.length === 8 ? padForCheck(head) : head) === null;
}

// imageProblem() checks the reset vector lies inside the image; for a
// vector table read back from flash, the image is all of flash.
function padForCheck(head) {
  const view = new Uint8Array(MAX_IMAGE_SIZE);
  view.set(head);
  return view;
}

// Starts the firmware (or, after a settings-only change, restarts it).
export async function startFirmware(boot) {
  await boot.go(FLASH_BASE);
}

// The SHA-256 of `bytes` as lowercase hex (WebCrypto, in the browser and Node).
export async function sha256Hex(bytes) {
  const digest = await crypto.subtle.digest('SHA-256', bytes);
  return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, '0')).join('');
}
