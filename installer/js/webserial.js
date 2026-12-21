// webserial.js: the FTDI adapter as a stm32boot.js transport, over Web
// Serial (Chrome and Edge). Kept thin: the logic it carries is ByteQueue's,
// which the tests cover.

import { ByteQueue } from './byte_queue.js';

// AN2606: the bootloader's USART is 8E1 and measures the baud rate from the
// 0x7F sync byte. Its tolerance is tight below the nominal rate, so stay at
// a common rate any FTDI adapter makes exactly.
export const BOOTLOADER_SERIAL = { baudRate: 57600, dataBits: 8, parity: 'even', stopBits: 1, flowControl: 'none' };

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

export class WebSerialTransport {
  constructor(port) {
    this.port = port;
    this.queue = new ByteQueue();
    this._reader = null;
    this._pump = null;
  }

  async open() {
    await this.port.open(BOOTLOADER_SERIAL);
    this._pump = this._readLoop();
  }

  async _readLoop() {
    while (this.port.readable) {
      this._reader = this.port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await this._reader.read();
          if (done) return;
          if (value) this.queue.push(value);
        }
      } catch (e) {
        // A framing or parity error ends this reader; the port carries on.
        if (!this.port.readable) {
          this.queue.close(e);
          return;
        }
      } finally {
        this._reader.releaseLock();
        this._reader = null;
      }
    }
    this.queue.close();
  }

  // Resets the bridge: DTR is AC-coupled to NRST, so asserting it (driving
  // the line low) pulses reset. With SW_BOOT held, or on a blank chip, it
  // starts in the bootloader.
  async reset() {
    await this.port.setSignals({ dataTerminalReady: false, requestToSend: false });
    await sleep(100);
    await this.port.setSignals({ dataTerminalReady: true });
    await sleep(150);  // reset pulse (~10-20 ms) and the bootloader's start
    this.queue.clear();
  }

  async write(bytes) {
    const writer = this.port.writable.getWriter();
    try {
      await writer.write(bytes);
    } finally {
      writer.releaseLock();
    }
  }

  read(n, timeoutMs) { return this.queue.read(n, timeoutMs); }

  clear() { this.queue.clear(); }

  async close() {
    try {
      if (this._reader) await this._reader.cancel();
      await this._pump;
    } catch (_) { /* already gone */ }
    await this.port.close();
  }
}
