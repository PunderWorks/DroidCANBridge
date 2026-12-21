// byte_queue.js: bytes arriving from a serial port, read back in exact
// counts with a timeout. The WebSerial transport pushes what its reader gets;
// the bootloader client reads what it expects.

export class TimeoutError extends Error {
  constructor(message) {
    super(message);
    this.name = 'TimeoutError';
  }
}

export class ByteQueue {
  constructor() {
    this._chunks = [];
    this._length = 0;
    this._waiter = null;
    this._closed = null;  // an Error once the source is gone
  }

  get length() { return this._length; }

  push(bytes) {
    if (!bytes.length) return;
    this._chunks.push(Uint8Array.from(bytes));
    this._length += bytes.length;
    this._wake();
  }

  // No more bytes will come: pending and later reads fail with `error`
  // once what's queued runs out.
  close(error) {
    this._closed = error || new Error('Serial port closed');
    this._wake();
  }

  // Throws away everything queued (stale bytes from before a command).
  clear() {
    this._chunks = [];
    this._length = 0;
  }

  // Exactly `n` bytes, waiting up to `timeoutMs` (may be Infinity) for them all.
  async read(n, timeoutMs) {
    const deadline = Date.now() + timeoutMs;
    while (this._length < n) {
      if (this._closed) throw this._closed;
      const left = deadline - Date.now();
      if (left <= 0) throw new TimeoutError(`Timed out waiting for ${n} byte(s), got ${this._length}`);
      await new Promise((resolve) => {
        // Infinity: wait with no timer (nothing then keeps the process alive).
        const timer = Number.isFinite(left) ? setTimeout(() => { this._waiter = null; resolve(); }, left) : null;
        this._waiter = () => { clearTimeout(timer); this._waiter = null; resolve(); };
      });
    }
    return this._take(n);
  }

  _take(n) {
    const out = new Uint8Array(n);
    let filled = 0;
    while (filled < n) {
      const head = this._chunks[0];
      const count = Math.min(head.length, n - filled);
      out.set(head.subarray(0, count), filled);
      filled += count;
      if (count === head.length) this._chunks.shift();
      else this._chunks[0] = head.subarray(count);
    }
    this._length -= n;
    return out;
  }

  _wake() {
    if (this._waiter) this._waiter();
  }
}
