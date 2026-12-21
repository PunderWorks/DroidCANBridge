// fake_serial.mjs: a Web Serial SerialPort for the browser tests, whose
// streams lead to test/fake_bootloader.mjs's simulated STM32. Loaded by the
// page through the navigator.serial the tests install.
import { FakeBootloader } from '../test/fake_bootloader.mjs';
import { encodeSettings } from '../js/settings.js';

const fromHex = (hex) => Uint8Array.from(hex.match(/../g) || [], (h) => parseInt(h, 16));

export class FakePort {
  // options: { chip: FakeBootloader options, flash: [[address, hex]],
  //            settings: config, silent: never answer }
  constructor(options = {}) {
    this.chip = new FakeBootloader(options.chip || {});
    this.chip.silent = !!options.silent;
    for (const [address, hex] of options.flash || []) this.chip.flash.set(fromHex(hex), address - 0x08000000);
    if (options.settings) this.chip.flash.set(encodeSettings(options.settings), 0x0803f800 - 0x08000000);
    this.signals = [];
    this.opened = null;
    this.closed = false;
    this.readable = null;
    this.writable = null;
  }

  async open(options) {
    this.opened = options;
    const chip = this.chip;
    this.readable = new ReadableStream({
      async pull(controller) {
        try {
          controller.enqueue(await chip.out.read(Math.max(1, chip.out.length), Infinity));
        } catch (_) {
          controller.close();
        }
      },
    });
    this.writable = new WritableStream({ write(chunk) { chip.transport.write(chunk); } });
  }

  async setSignals(signals) { this.signals.push(signals); }

  async close() {
    this.closed = true;
    this.readable = null;
    this.writable = null;
  }
}
