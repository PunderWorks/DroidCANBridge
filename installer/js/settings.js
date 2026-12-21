// settings.js: the bridge's settings record, as src/core/settings.{h,cpp}
// define it. The two are held together by the same golden records
// (test/test_core/test_core.cpp and installer/test/settings.test.mjs).
//
// Layout v1, little-endian, 52 bytes, written padded to 64 with 0xFF:
//   0 u32 magic "DCBS" | 4 u8 layout 1 | 5 u8 node ID | 6 u8 profile
//   7 u8 format | 8 u32 baud | 12 char label[33] | 45 u8 reserved[3]
//   48 u32 CRC-32 of bytes 0-47

export const SETTINGS_ADDRESS = 0x0803f800;
export const SETTINGS_SIZE = 52;
export const SETTINGS_WRITE_SIZE = 64;
const MAGIC = 0x53424344;
const LAYOUT = 1;
const LABEL_OFFSET = 12;
const LABEL_FIELD = 33;
const CRC_OFFSET = 48;

export const NODE_ID_MIN = 70;  // PunderCAN node_ids: the bridge block
export const NODE_ID_MAX = 99;
export const DEFAULT_NODE_ID = 70;
export const LABEL_MAX = 32;
export const BAUD_MIN = 1200;
export const BAUD_MAX = 1000000;

// punderworks.serial formats.
export const FORMATS = [
  { id: 0, name: '8N1' },
  { id: 1, name: '8E1' },
  { id: 2, name: '8O1' },
  { id: 3, name: '8N2' },
];

// As src/core/profiles.cpp: ids are PunderCAN's GetPortInfo PROFILE_*.
export const PROFILES = [
  { id: 1, key: 'astropixels', name: 'AstroPixels', baud: 9600, format: 0 },
  { id: 2, key: 'psipro', name: 'PSI Pro', baud: 2400, format: 0 },
  { id: 3, key: 'maestro', name: 'Pololu Maestro', baud: 9600, format: 0 },
  { id: 4, key: 'hcr', name: 'HCR Vocalizer', baud: 9600, format: 0 },
  { id: 0, key: 'custom', name: 'Custom', baud: 9600, format: 0 },
];
export const PROFILE_CUSTOM = 0;

export function findProfile(id) {
  return PROFILES.find((p) => p.id === id) || null;
}

export function defaultConfig() {
  return { nodeId: DEFAULT_NODE_ID, profile: PROFILE_CUSTOM, baud: 9600, format: 0, label: '' };
}

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

// CRC-32 (IEEE, as zlib's crc32 and PunderCAN's punder_can::crc32).
export function crc32(bytes) {
  let c = 0xffffffff;
  for (const b of bytes) c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

const printable = (code) => code >= 0x20 && code <= 0x7e;

// Why `config` can't be stored, or null if it can. The same rules as the
// firmware's valuesOk(), with messages for the form.
export function configProblem(c) {
  if (!Number.isInteger(c.nodeId) || c.nodeId < NODE_ID_MIN || c.nodeId > NODE_ID_MAX) {
    return `Node ID must be ${NODE_ID_MIN}-${NODE_ID_MAX}.`;
  }
  if (!Number.isInteger(c.profile) || c.profile < 0 || c.profile > 255) return 'Unknown profile.';
  if (!Number.isInteger(c.baud) || c.baud < BAUD_MIN || c.baud > BAUD_MAX) {
    return `Baud rate must be ${BAUD_MIN}-${BAUD_MAX}.`;
  }
  if (!FORMATS.some((f) => f.id === c.format)) return 'Unknown serial format.';
  if (typeof c.label !== 'string' || c.label.length > LABEL_MAX) {
    return `Label can be at most ${LABEL_MAX} characters.`;
  }
  for (let i = 0; i < c.label.length; i++) {
    if (!printable(c.label.charCodeAt(i))) return 'Label can only use plain ASCII letters, digits, spaces and punctuation.';
  }
  return null;
}

// The record for `config`: SETTINGS_WRITE_SIZE bytes. Throws if it can't be stored.
export function encodeSettings(c) {
  const problem = configProblem(c);
  if (problem) throw new Error(problem);
  const out = new Uint8Array(SETTINGS_WRITE_SIZE).fill(0xff);
  out.fill(0, 0, SETTINGS_SIZE);
  const v = new DataView(out.buffer);
  v.setUint32(0, MAGIC, true);
  out[4] = LAYOUT;
  out[5] = c.nodeId;
  out[6] = c.profile;
  out[7] = c.format;
  v.setUint32(8, c.baud, true);
  for (let i = 0; i < c.label.length; i++) out[LABEL_OFFSET + i] = c.label.charCodeAt(i);
  v.setUint32(CRC_OFFSET, crc32(out.subarray(0, CRC_OFFSET)), true);
  return out;
}

// { status, config }: status as the firmware's settingsStatusName(); config
// only when status is 'ok'.
export function decodeSettings(bytes) {
  if (bytes.length < SETTINGS_SIZE) return { status: 'unrecognized', config: null };
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const magic = v.getUint32(0, true);
  if (magic === 0xffffffff) return { status: 'not configured', config: null };
  if (magic !== MAGIC) return { status: 'unrecognized', config: null };
  if (bytes[4] !== LAYOUT) return { status: 'newer layout', config: null };
  if (v.getUint32(CRC_OFFSET, true) !== crc32(bytes.subarray(0, CRC_OFFSET))) {
    return { status: 'damaged', config: null };
  }
  const field = bytes.subarray(LABEL_OFFSET, LABEL_OFFSET + LABEL_FIELD);
  const end = field.indexOf(0);
  const labelOk = end >= 0 && field.subarray(0, end).every(printable) && field.subarray(end).every((b) => b === 0);
  if (!labelOk || bytes[45] || bytes[46] || bytes[47]) return { status: 'out of range', config: null };
  const config = {
    nodeId: bytes[5],
    profile: bytes[6],
    format: bytes[7],
    baud: v.getUint32(8, true),
    label: String.fromCharCode(...field.subarray(0, end)),
  };
  if (configProblem(config)) return { status: 'out of range', config: null };
  return { status: 'ok', config };
}
