// fake_bootloader.mjs: an STM32C092 ROM bootloader, as AN3155 describes it,
// behind a transport like WebSerialTransport. It parses each command byte by
// byte, checks every checksum, and keeps 256 KB of flash that (like real
// flash) can only be written where it is erased.

import { ByteQueue } from '../js/byte_queue.js';

const ACK = 0x79;
const NACK = 0x1f;
const FLASH_BASE = 0x08000000;
const FLASH_SIZE = 256 * 1024;
const PAGE = 2048;
const OPTR_ADDRESS = 0x1fff7800;

export class FakeBootloader {
  constructor({ productId = 0x44d, commands = [0x00, 0x01, 0x02, 0x11, 0x21, 0x31, 0x44, 0x63, 0x73, 0x82, 0x92], optr = 0x1fffeeaa } = {}) {
    this.productId = productId;
    this.commands = commands;
    this.flash = new Uint8Array(FLASH_SIZE).fill(0xff);
    this.optr = optr;
    this.synced = false;
    this.started = null;      // address GO ran
    this.log = [];            // ['erase', page] / ['write', address, length]
    this.failAfterWrites = Infinity;  // simulate the cable coming out
    this.silent = false;      // never answers sync
    this.refuse = new Set();  // command codes to NACK
    this._in = new ByteQueue();
    this.out = new ByteQueue();
    this._run();
  }

  // The transport the installer sees.
  get transport() {
    return {
      write: async (bytes) => { this._in.push(bytes); },
      read: (n, ms) => this.out.read(n, ms),
      clear: () => this.out.clear(),
    };
  }

  // True while the chip would start in the bootloader at reset (empty flash).
  get looksEmpty() {
    return this.flash[0] === 0xff && this.flash[1] === 0xff && this.flash[2] === 0xff && this.flash[3] === 0xff;
  }

  _reply(...bytes) { this.out.push(Uint8Array.from(bytes)); }

  async _next(n = 1) { return this._in.read(n, Infinity); }

  async _byte() { return (await this._next(1))[0]; }

  async _address() {
    const b = await this._next(5);
    if ((b[0] ^ b[1] ^ b[2] ^ b[3]) !== b[4]) return null;
    return ((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) >>> 0;
  }

  _readable(address, length) {
    if (address >= FLASH_BASE && address + length <= FLASH_BASE + FLASH_SIZE) {
      return this.flash.subarray(address - FLASH_BASE, address - FLASH_BASE + length);
    }
    if (address === OPTR_ADDRESS && length === 4) {
      return Uint8Array.of(this.optr & 0xff, (this.optr >>> 8) & 0xff, (this.optr >>> 16) & 0xff, this.optr >>> 24);
    }
    return null;
  }

  async _run() {
    try {
      for (;;) {
        const code = await this._byte();
        if (!this.synced) {
          if (code === 0x7f && !this.silent) { this.synced = true; this._reply(ACK); }
          continue;
        }
        const check = await this._byte();
        if ((code ^ check) !== 0xff || !this.commands.includes(code) || this.refuse.has(code)) {
          this._reply(NACK);
          continue;
        }
        await this._command(code);
      }
    } catch (_) { /* closed */ }
  }

  async _command(code) {
    switch (code) {
      case 0x00:
        this._reply(ACK, this.commands.length, 0x31, ...this.commands, ACK);
        return;
      case 0x02:
        this._reply(ACK, 1, this.productId >> 8, this.productId & 0xff, ACK);
        return;
      case 0x11: {
        this._reply(ACK);
        const address = await this._address();
        if (address === null) return this._reply(NACK);
        this._reply(ACK);
        const [n, nc] = await this._next(2);
        const data = (n ^ nc) === 0xff ? this._readable(address, n + 1) : null;
        if (!data) return this._reply(NACK);
        this._reply(ACK, ...data);
        return;
      }
      case 0x31: {
        this._reply(ACK);
        const address = await this._address();
        if (address === null) return this._reply(NACK);
        this._reply(ACK);
        const n = await this._byte();
        const data = await this._next(n + 1);
        const sum = await this._byte();
        const ok = data.reduce((a, b) => a ^ b, n) === sum &&
          address >= FLASH_BASE && address + data.length <= FLASH_BASE + FLASH_SIZE && address % 8 === 0;
        if (!ok) return this._reply(NACK);
        if (this.log.filter((e) => e[0] === 'write').length >= this.failAfterWrites) {
          this.out.close(new Error('Serial port closed'));
          this._in.close();
          return;
        }
        const at = address - FLASH_BASE;
        for (let i = 0; i < data.length; i++) this.flash[at + i] &= data[i];  // flash only clears bits
        this.log.push(['write', address, data.length]);
        this._reply(ACK);
        return;
      }
      case 0x44: {
        this._reply(ACK);
        const nb = await this._next(2);
        const count = ((nb[0] << 8) | nb[1]) + 1;
        const pb = await this._next(2 * count);
        const sum = await this._byte();
        if ([...nb, ...pb].reduce((a, b) => a ^ b, 0) !== sum) return this._reply(NACK);
        for (let i = 0; i < count; i++) {
          const page = (pb[2 * i] << 8) | pb[2 * i + 1];
          if (page >= FLASH_SIZE / PAGE) return this._reply(NACK);
          this.flash.fill(0xff, page * PAGE, (page + 1) * PAGE);
          this.log.push(['erase', page]);
        }
        this._reply(ACK);
        return;
      }
      case 0x43: {
        this._reply(ACK);
        const n = await this._byte();
        const pages = await this._next(n + 1);
        const sum = await this._byte();
        if (pages.reduce((a, b) => a ^ b, n) !== sum) return this._reply(NACK);
        for (const page of pages) {
          this.flash.fill(0xff, page * PAGE, (page + 1) * PAGE);
          this.log.push(['erase', page]);
        }
        this._reply(ACK);
        return;
      }
      case 0x21: {
        this._reply(ACK);
        const address = await this._address();
        if (address === null) return this._reply(NACK);
        this.started = address;
        this._reply(ACK);
        return;
      }
      default:
        this._reply(NACK);
    }
  }
}
