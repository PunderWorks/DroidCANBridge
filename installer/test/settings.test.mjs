import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  configProblem, crc32, decodeSettings, defaultConfig, encodeSettings, findProfile,
  PROFILES, SETTINGS_SIZE, SETTINGS_WRITE_SIZE,
} from '../js/settings.js';

// The golden records of test/test_core/test_core.cpp (computed with Python
// struct + zlib.crc32): firmware and installer must agree on every byte.
const VECTORS = [
  { config: { nodeId: 71, profile: 2, format: 0, baud: 2400, label: 'dome-psi' },
    hex: '444342530147020060090000646f6d652d7073690000000000000000000000000000000000000000000000000000000084bf7d66' },
  { config: { nodeId: 99, profile: 4, format: 0, baud: 9600, label: 'HCR body vocalizer' },
    hex: '44434253016304008025000048435220626f647920766f63616c697a65720000000000000000000000000000000000003d3fd63f' },
  { config: { nodeId: 70, profile: 0, format: 0, baud: 9600, label: '' },
    hex: '44434253014600008025000000000000000000000000000000000000000000000000000000000000000000000000000037c619c5' },
  { config: { nodeId: 85, profile: 3, format: 1, baud: 115200, label: 'legs' },
    hex: '444342530155030100c201006c6567730000000000000000000000000000000000000000000000000000000000000000f0c993ab' },
];

const fromHex = (hex) => Uint8Array.from(hex.match(/../g), (h) => parseInt(h, 16));
const golden = () => fromHex(VECTORS[0].hex);
function reseal(rec) {
  new DataView(rec.buffer).setUint32(48, crc32(rec.subarray(0, 48)), true);
  return rec;
}

test('crc32 matches zlib', () => {
  assert.equal(crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
  assert.equal(crc32(new Uint8Array(0)), 0);
});

test('encode matches the golden bytes, padded with 0xFF', () => {
  for (const v of VECTORS) {
    const out = encodeSettings(v.config);
    assert.equal(out.length, SETTINGS_WRITE_SIZE);
    assert.deepEqual(out.subarray(0, SETTINGS_SIZE), fromHex(v.hex));
    assert.ok(out.subarray(SETTINGS_SIZE).every((b) => b === 0xff));
  }
});

test('decode reads the golden bytes', () => {
  for (const v of VECTORS) assert.deepEqual(decodeSettings(fromHex(v.hex)), { status: 'ok', config: v.config });
});

test('an erased page is not configured', () => {
  assert.equal(decodeSettings(new Uint8Array(64).fill(0xff)).status, 'not configured');
});

test('foreign, newer, short and damaged records are refused', () => {
  let rec = golden();
  rec[0] ^= 1;
  assert.equal(decodeSettings(rec).status, 'unrecognized');
  rec = golden();
  rec[4] = 2;
  assert.equal(decodeSettings(reseal(rec)).status, 'newer layout');
  assert.equal(decodeSettings(golden().subarray(0, 51)).status, 'unrecognized');
  for (let i = 5; i < SETTINGS_SIZE; i++) {
    rec = golden();
    rec[i] ^= 0x10;
    assert.equal(decodeSettings(rec).status, 'damaged', `byte ${i}`);
  }
});

test('out-of-range values are refused, as the firmware does', () => {
  const cases = [[5, 69], [5, 100], [7, 4], [12, 0x07], [12, 0x80], [30, 0x78], [44, 0x78], [45, 1], [47, 1]];
  for (const [at, value] of cases) {
    const rec = golden();
    rec[at] = value;
    assert.equal(decodeSettings(reseal(rec)).status, 'out of range', `byte ${at} = ${value}`);
  }
  const rec = golden();
  rec.fill(0, 8, 12);  // baud 0
  assert.equal(decodeSettings(reseal(rec)).status, 'out of range');
});

test('a profile newer than this page still decodes', () => {
  const rec = golden();
  rec[6] = 42;
  assert.equal(decodeSettings(reseal(rec)).config.profile, 42);
});

test('encode refuses what the firmware would not accept', () => {
  const base = defaultConfig();
  assert.equal(configProblem(base), null);
  for (const bad of [
    { nodeId: 69 }, { nodeId: 100 }, { nodeId: 70.5 }, { baud: 1199 }, { baud: 1000001 },
    { format: 4 }, { profile: 256 }, { label: 'x'.repeat(33) }, { label: 'tab\there' }, { label: 'café' },
  ]) {
    assert.throws(() => encodeSettings({ ...base, ...bad }), Error, JSON.stringify(bad));
  }
  assert.doesNotThrow(() => encodeSettings({ ...base, label: 'x'.repeat(32) }));
});

test('profiles match the firmware table', () => {
  assert.deepEqual(PROFILES.map((p) => [p.id, p.key, p.baud]).sort((a, b) => a[0] - b[0]),
    [[0, 'custom', 9600], [1, 'astropixels', 9600], [2, 'psipro', 2400], [3, 'maestro', 9600], [4, 'hcr', 9600]]);
  assert.equal(findProfile(4).name, 'HCR Vocalizer');
  assert.equal(findProfile(42), null);
});
