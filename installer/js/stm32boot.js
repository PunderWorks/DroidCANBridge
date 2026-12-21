// stm32boot.js: a client for the STM32 ROM bootloader's USART protocol
// (ST AN3155), over any transport with
//   write(Uint8Array) -> Promise
//   read(n, timeoutMs) -> Promise<Uint8Array>   (exactly n bytes, or throws)
//   clear()                                       (drop stale input)
// The port must already be 8E1 (AN2606: the bootloader's USART is 8 data
// bits, even parity, 1 stop bit) and the chip already in the bootloader.

export const ACK = 0x79;
export const NACK = 0x1f;

export const CMD = {
  GET: 0x00,
  GET_ID: 0x02,
  READ: 0x11,
  GO: 0x21,
  WRITE: 0x31,
  ERASE: 0x43,
  EXTENDED_ERASE: 0x44,
};

export const MAX_TRANSFER = 256;  // bytes per READ or WRITE

export class NackError extends Error {
  constructor(what) {
    super(`The bootloader refused ${what}`);
    this.name = 'NackError';
  }
}

const COMMAND_TIMEOUT_MS = 1000;
const WRITE_TIMEOUT_MS = 2000;
// AN3155 gives no erase time; the C0 datasheet's page erase is up to 40 ms,
// and the bootloader does them one at a time.
const ERASE_TIMEOUT_PER_PAGE_MS = 100;
const ERASE_PAGES_PER_COMMAND = 32;

const xor = (bytes, start = 0) => bytes.reduce((a, b) => a ^ b, start);

function addressBytes(address) {
  const a = Uint8Array.of(address >>> 24, (address >>> 16) & 0xff, (address >>> 8) & 0xff, address & 0xff);
  return Uint8Array.of(...a, xor(a));
}

export class Stm32Boot {
  constructor(transport) {
    this.t = transport;
    this.commands = null;  // from GET
  }

  async _ack(what, timeoutMs = COMMAND_TIMEOUT_MS) {
    const [b] = await this.t.read(1, timeoutMs);
    if (b === ACK) return;
    if (b === NACK) throw new NackError(what);
    throw new Error(`Unexpected reply 0x${b.toString(16)} to ${what}`);
  }

  async _command(code, what) {
    await this.t.write(Uint8Array.of(code, code ^ 0xff));
    await this._ack(what);
  }

  // Starts the session: 0x7F lets the bootloader measure the baud rate. A
  // bootloader that is already synced takes 0x7F as an unknown command and
  // answers NACK, which is just as good.
  async sync(attempts = 5) {
    let last;
    for (let i = 0; i < attempts; i++) {
      this.t.clear();
      await this.t.write(Uint8Array.of(0x7f));
      try {
        const [b] = await this.t.read(1, 300);
        if (b === ACK || b === NACK) return;
        last = new Error(`Unexpected reply 0x${b.toString(16)} to sync`);
      } catch (e) {
        last = e;
      }
    }
    throw new Error(`No answer from the bootloader (${last.message})`);
  }

  // { version, commands }: the bootloader version (e.g. 0x31 = 3.1) and the
  // command codes it supports.
  async get() {
    await this._command(CMD.GET, 'GET');
    const [n] = await this.t.read(1, COMMAND_TIMEOUT_MS);
    const body = await this.t.read(n + 1, COMMAND_TIMEOUT_MS);
    await this._ack('GET');
    this.commands = Array.from(body.subarray(1));
    return { version: body[0], commands: this.commands };
  }

  // The product ID, e.g. 0x44D for the STM32C091/C092.
  async getId() {
    await this._command(CMD.GET_ID, 'GET ID');
    const [n] = await this.t.read(1, COMMAND_TIMEOUT_MS);
    const pid = await this.t.read(n + 1, COMMAND_TIMEOUT_MS);
    await this._ack('GET ID');
    return pid.reduce((a, b) => (a << 8) | b, 0);
  }

  async readMemory(address, length) {
    if (length < 1 || length > MAX_TRANSFER) throw new RangeError('READ takes 1-256 bytes');
    await this._command(CMD.READ, 'READ (memory protected?)');
    await this.t.write(addressBytes(address));
    await this._ack(`READ at 0x${address.toString(16)}`);
    await this.t.write(Uint8Array.of(length - 1, (length - 1) ^ 0xff));
    await this._ack('READ length');
    return this.t.read(length, COMMAND_TIMEOUT_MS);
  }

  // Writes 1-256 bytes, a multiple of 8 (the C0 programs flash a
  // double-word at a time).
  async writeMemory(address, data) {
    if (data.length < 1 || data.length > MAX_TRANSFER || data.length % 8) {
      throw new RangeError('WRITE takes 8-256 bytes, a multiple of 8');
    }
    await this._command(CMD.WRITE, 'WRITE (memory protected?)');
    await this.t.write(addressBytes(address));
    await this._ack(`WRITE at 0x${address.toString(16)}`);
    const frame = new Uint8Array(data.length + 2);
    frame[0] = data.length - 1;
    frame.set(data, 1);
    frame[frame.length - 1] = xor(data, data.length - 1);
    await this.t.write(frame);
    await this._ack(`WRITE at 0x${address.toString(16)}`, WRITE_TIMEOUT_MS);
  }

  // Erases flash pages by number, with whichever erase command GET listed.
  async erasePages(pages) {
    if (!this.commands) await this.get();
    const extended = this.commands.includes(CMD.EXTENDED_ERASE);
    if (!extended && !this.commands.includes(CMD.ERASE)) throw new Error('This bootloader has no erase command');
    for (let i = 0; i < pages.length; i += ERASE_PAGES_PER_COMMAND) {
      const batch = pages.slice(i, i + ERASE_PAGES_PER_COMMAND);
      let body;
      if (extended) {
        await this._command(CMD.EXTENDED_ERASE, 'EXTENDED ERASE');
        body = new Uint8Array(2 + 2 * batch.length + 1);
        body[0] = (batch.length - 1) >> 8;
        body[1] = (batch.length - 1) & 0xff;
        batch.forEach((p, j) => { body[2 + 2 * j] = p >> 8; body[3 + 2 * j] = p & 0xff; });
      } else {
        await this._command(CMD.ERASE, 'ERASE');
        body = new Uint8Array(1 + batch.length + 1);
        body[0] = batch.length - 1;
        body.set(batch, 1);
      }
      body[body.length - 1] = xor(body.subarray(0, body.length - 1));
      await this.t.write(body);
      await this._ack(`erasing pages ${batch[0]}-${batch[batch.length - 1]}`,
        COMMAND_TIMEOUT_MS + ERASE_TIMEOUT_PER_PAGE_MS * batch.length);
    }
  }

  // Runs the code at `address` (the bootloader reads its vector table).
  async go(address) {
    await this._command(CMD.GO, 'GO');
    await this.t.write(addressBytes(address));
    await this._ack('GO');
  }
}
