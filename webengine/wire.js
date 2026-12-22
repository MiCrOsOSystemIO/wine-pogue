'use strict';
/* What every part of the helper shares: message data, status codes, and the app's settings */

const S_OK = 0, S_FALSE = 1, E_FAIL = 0x80004005 | 0, E_ABORT = 0x80004004 | 0;

class Reader {
  constructor(buf) { this.buf = buf; this.at = 0; }
  u32() { const v = this.at + 4 <= this.buf.length ? this.buf.readUInt32LE(this.at) : 0; this.at += 4; return v; }
  i32() { return this.u32() | 0; }
  f64() { const v = this.at + 8 <= this.buf.length ? this.buf.readDoubleLE(this.at) : 0; this.at += 8; return v; }
  bytes() { const n = this.u32(), v = this.buf.subarray(this.at, this.at + n); this.at += (n + 3) & ~3; return v; }
  str() { const n = this.u32() * 2, v = this.buf.toString('utf16le', this.at, this.at + n); this.at += (n + 3) & ~3; return v; }
}

class Writer {
  constructor() { this.parts = []; this.size = 0; }
  add(b) { this.parts.push(b); this.size += b.length; const pad = -b.length & 3; if (pad) { this.parts.push(Buffer.alloc(pad)); this.size += pad; } return this; }
  u32(v) { const b = Buffer.allocUnsafe(4); b.writeUInt32LE(v >>> 0); return this.add(b); }
  f64(v) { const b = Buffer.allocUnsafe(8); b.writeDoubleLE(v); return this.add(b); }
  str(s) { s = s == null ? '' : String(s); this.u32(s.length); return this.add(Buffer.from(s, 'utf16le')); }
  bytes(b) { this.u32(b.length); return this.add(b); }
}

/* set from the app's first message */
const config = { language: 'en-US', offline: false, blocked: [], drives: new Map() };

module.exports = { Reader, Writer, S_OK, S_FALSE, E_FAIL, E_ABORT, config, log() {} };
