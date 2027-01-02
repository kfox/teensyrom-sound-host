// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

import { BUS_HZ, CPU_HZ, enginesFor, sid } from './lib/bench.mjs';

const PAL_HZ = 985248, USB_HZ = 48000, BLOCK = 64;
const STA_CYCLES = 4;
const TRIANGLE = 0x10, SAWTOOTH = 0x20, PULSE = 0x40, NOISE = 0x80, GATE = 0x01, SYNC = 0x02, RING = 0x04;

const at = (cycle, ...pairs) => pairs.map(([register, value], n) => ({ cycle: cycle + n * STA_CYCLES, address: 0xD400 + register, value }));
const end = (cycle) => ({ cycle, address: 0xD41F, value: 0 });

test('the launched file picks the engine', () => {
  const picks = {
    '/play.sfx': 'sfx', '/music/PLAY.SFX': 'sfx', '': 'sfx',
    '/magic.mgv': 'mgv', '/MAGIC.MGV': 'mgv', '/8580.mgv': 'mgv', '/speech.s64': 's64', '/SPEECH.S64': 's64',
    '/hearsay.hsy': 'hsy', '/HEARSAY.HSY': 'hsy', '/3812.hsy': 'hsy',
    '/play.dmx': 'dmx', '/PLAY.DMX': 'dmx', '/8580.dmx': 'dmx',
    '/play.rsd': '6581', '/PLAY.RSD': '6581', '/6581.rsd': '6581',
    '/8580.rsd': '8580', '/music/my 8580.rsd': '8580', '/8580/play.rsd': '6581', '/8580.sfx': 'sfx',
    '/3812.sfx': '3812', '/music/my 3812.SFX': '3812', '/3812/play.sfx': 'sfx', '/3812.rsd': '6581',
    '/midi.sfx': 'midi', '/music/MIDI 3812.SFX': 'midi', '/midi/play.sfx': 'sfx', '/my midi.sfx': 'sfx', '/midi.rsd': '6581',
  };
  assert.deepEqual(enginesFor(Object.keys(picks)), Object.values(picks));
});

// Three voices through every waveform, ring modulation, sync, a filter sweep and volume samples.
function tune(busHz, seconds = 2) {
  const script = [...at(0, [0x18, 0x1F], [0x17, 0xF3], [0x05, 0x09], [0x06, 0xA8], [0x0C, 0x22], [0x0D, 0x88], [0x13, 0x00], [0x14, 0xF4])];
  const waves = [TRIANGLE, SAWTOOTH, PULSE, NOISE, TRIANGLE | PULSE, SAWTOOTH | PULSE, TRIANGLE | RING, SAWTOOTH | SYNC];
  const frame = Math.round(busHz / 50);
  for (let tick = 0; tick < seconds * 50; tick++) {
    const note = Math.floor(tick / 8), on = tick % 8 < 5 ? GATE : 0;
    const pitch = 0x0800 + (note * 733) % 0x3000;
    script.push(...at(100 + tick * frame,
      [0x00, pitch & 0xFF], [0x01, pitch >> 8], [0x03, 0x08], [0x04, waves[note % 8] | on],
      [0x07, tick * 7 & 0xFF], [0x08, 0x10 + tick % 5], [0x0A, 0x04], [0x0B, waves[(note + 3) % 8] | on],
      [0x0E, 0x40], [0x0F, 0x03], [0x12, waves[(note + 5) % 8] | on],
      [0x15, tick & 7], [0x16, (tick * 5) & 0xFF], [0x18, 0x10 | (tick % 16)]));
  }
  return [...script, end(seconds * busHz)];
}

const sha256 = (samples) => crypto.createHash('sha256').update(Buffer.from(samples.buffer, samples.byteOffset, samples.byteLength)).digest('hex');
const peakOf = (samples) => samples.reduce((peak, s) => Math.max(peak, Math.abs(s)), 0);

// assert.deepEqual() takes minutes to describe how two long arrays differ.
function assertSame(played, expected) {
  assert.equal(played.length, expected.length);
  const differs = played.findIndex((level, n) => level !== expected[n]);
  assert.equal(differs, -1, `sample ${differs} is ${played[differs]}, not ${expected[differs]}`);
}

const GOLDEN = {
  6581: '39853dd369e7e838f67b9fe5d2bb4b56f72f32a8005f9768bae5bcd10dfe35b8',
  8580: '57bdae2f3678905e47d1ae183cf8d94a2b6c9850434dfd008370ddef1d7d7cc3',
};

for (const [model, golden] of Object.entries(GOLDEN)) {
  for (const [standard, busHz] of [['NTSC', BUS_HZ], ['PAL', PAL_HZ]]) {
    test(`${model}, ${standard}: every write lands on its own bus cycle`, () => {
      const script = tune(busHz);
      const played = sid(script, { model, busHz });
      assert.ok(peakOf(played) > 1000, `peak ${peakOf(played)}`);
      assertSame(played, sid(script, { how: 'reference', model, busHz }).subarray(0, played.length));
    });
  }

  test(`${model} sounds as it always has`, () => assert.equal(sha256(sid(tune(BUS_HZ), { model })), golden));
}

test('the output runs at 48 kHz', () => {
  const { length } = sid([end(BUS_HZ * 5)]);
  assert.ok(length <= USB_HZ * 5 && length > USB_HZ * 5 - 2 * BLOCK, `${length} samples`);
});

test('the sound is the same however late the renderer runs', () => {
  const late = sid(tune(BUS_HZ), { renderEvery: 3000 });
  assertSame(late, sid(tune(BUS_HZ)).subarray(0, late.length));
});

test('the cycle counter wrapping between a write and its sample does not move the sound', () => {
  const script = tune(BUS_HZ);
  const stamp = Math.floor(script[script.length >> 1].cycle * CPU_HZ / BUS_HZ);
  assertSame(sid(script, { firstStamp: (2 ** 32 - 1 - stamp) }), sid(script));
});
