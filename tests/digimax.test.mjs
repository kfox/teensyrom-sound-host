// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';

import { BUS_HZ, CPU_HZ, digimax } from './lib/bench.mjs';

const USB_HZ = 48000, BLOCK = 64;
const PORT_A = 0xDD00, PORT_B = 0xDD01, DIRECTION_A = 0xDD02, DIRECTION_B = 0xDD03;
const PA2 = 0x04, PA3 = 0x08;
const SIDES = { left: [PA3, PA2], right: [PA3 | PA2, 0] };   // as mk1-channel-test, by the board's designer, has them
const STA_CYCLES = 4;

const at = (cycle, ...pairs) => pairs.map(([address, value], n) => ({ cycle: cycle + n * STA_CYCLES, address, value }));
const end = (cycle) => ({ cycle, address: 0xD020, value: 0 });
const KERNAL_START = at(0, [PORT_A, 0x07], [DIRECTION_A, 0x3F]);
const SET_UP = [...KERNAL_START, ...at(8, [DIRECTION_B, 0xFF])];

const peakOf = (samples) => samples.reduce((peak, s) => Math.max(peak, Math.abs(s)), 0);
const spread = (samples) => Math.max(...samples) - Math.min(...samples);

// Writes a sine to each list of writes in turn, at rate samples a second.
function play(channels, { hz = 440, rate = 11025, seconds = 0.5, peak = 127, setUp = SET_UP } = {}) {
  const script = [...setUp];
  for (let n = 0; n < rate * seconds; n++) {
    const level = Math.round(128 + peak * Math.sin(2 * Math.PI * hz * n / rate));
    script.push(...at(100 + Math.round(n * BUS_HZ / rate), ...channels.flatMap((channel) => channel(level))));
  }
  return [...script, end(Math.round(BUS_HZ * seconds) + 200)];
}
const userPort = (select) => (level) => [[PORT_A, 0x03 | select], [PORT_B, level]];
const cartridge = (dac) => (level) => [[0xDE00 + dac, level]];

for (const [side, selects] of Object.entries(SIDES)) {
  for (const select of selects) {
    test(`PA3 ${select & PA3 ? 'high' : 'low'} and PA2 ${select & PA2 ? 'high' : 'low'} play on the ${side}`, () => {
      const played = digimax(play([userPort(select)]));
      assert.ok(spread(played[side].subarray(4800)) > 30000, `${spread(played[side])}`);
      assert.equal(peakOf(played[side === 'left' ? 'right' : 'left']), 0);
    });
  }
}

test('the cartridge has its DACs A to D at $DE00-$DE03, on the same sides', () => {
  const heard = [0, 1, 2, 3].map((dac) => {
    const { left, right } = digimax(play([cartridge(dac)], { setUp: [] }));
    return `${peakOf(left) ? 'left' : ''}${peakOf(right) ? 'right' : ''}`;
  });
  assert.deepEqual(heard, ['left', 'right', 'right', 'left']);
});

test('the user port and the cartridge make the same sound', () => {
  const late = ([write]) => [[0xD020, 0], write];   // as late as the user port's second write
  const viaCartridge = digimax(play([(level) => late(cartridge(0)(level))], { setUp: [] }));
  assert.deepEqual(viaCartridge.left, digimax(play([userPort(PA3)])).left);
});

test('two DACs on one side add up, and reach full scale without clipping', () => {
  const one = digimax(play([userPort(PA3)], { seconds: 2 })).left.subarray(USB_HZ);
  const both = digimax(play([userPort(PA3), userPort(PA2)], { seconds: 2 })).left.subarray(USB_HZ);
  const ratio = spread(both) / spread(one);
  assert.ok(Math.abs(ratio - 2) < 0.02, `${ratio}`);
  assert.ok(peakOf(both) > 32000 && peakOf(both) < 32767, `${peakOf(both)}`);
});

test('a step of both DACs on a side is cut off at full scale', () => {
  const both = (cycle, level) => at(cycle, [0xDE00, level], [0xDE03, level]);
  const { left } = digimax([...both(100, 255), ...both(BUS_HZ >> 1, 0), end(BUS_HZ)]);
  assert.equal(Math.max(...left), 32767);
  assert.equal(Math.min(...left), -32768);
  assert.ok(left.subarray(10, 1000).every((level) => level > 0), 'the step up wraps');
  assert.ok(left.subarray((USB_HZ >> 1) + 10, (USB_HZ >> 1) + 1000).every((level) => level < 0), 'the step down wraps');
});

test('selecting another DAC keeps the level of the one before', () => {
  const held = digimax([...SET_UP, ...at(100, [PORT_A, 0x03 | PA3], [PORT_B, 200], [PORT_A, 0x03]), end(5000)]);
  const same = digimax([...SET_UP, ...at(100, [PORT_A, 0x03 | PA3], [PORT_B, 200]), end(5000)]);
  assert.deepEqual(held.left, same.left);
  assert.equal(peakOf(held.right), 0);
});

test('a port B that is still all inputs gives the chip its pull-ups', () => {
  const floating = digimax([...KERNAL_START, ...at(100, [PORT_B, 0]), end(5000)]);
  const driven = digimax([...SET_UP, ...at(100, [PORT_B, 255]), end(5000)]);
  assert.ok(peakOf(floating.left) > 30000);
  assert.deepEqual(floating.left, driven.left);
});

test('a PA3 that is still an input selects as if it were high', () => {
  const onlyPa2Out = at(0, [PORT_A, 0x00], [DIRECTION_A, PA2], [DIRECTION_B, 0xFF]);
  const { left, right } = digimax(play([(level) => [[PORT_B, level]]], { setUp: onlyPa2Out }));
  assert.ok(peakOf(left) > 10000);
  assert.equal(peakOf(right), 0);
});

// The share of a tone in the samples, by correlation with it.
function levelOf(samples, hz) {
  let sine = 0, cosine = 0;
  samples.forEach((y, n) => {
    sine += y * Math.sin(2 * Math.PI * hz * n / USB_HZ);
    cosine += y * Math.cos(2 * Math.PI * hz * n / USB_HZ);
  });
  return 2 * Math.hypot(sine, cosine) / samples.length;
}

test('a tone keeps its pitch and level, and folds nothing back from above 24 kHz', () => {
  const [hz, rate] = [1000, 11025];
  const played = digimax(play([userPort(PA3)], { hz, rate, seconds: 1.2 })).left.subarray(9600, 9600 + USB_HZ);
  const tone = levelOf(played, hz);
  assert.ok(Math.abs(20 * Math.log10(tone / 16319)) < 0.2, `${tone}`);
  for (const image of [3, 4, 5].flatMap((n) => [n * rate - hz, n * rate + hz]).filter((f) => f > USB_HZ / 2)) {
    const folded = 20 * Math.log10(levelOf(played, Math.abs(USB_HZ - image)) / tone);
    assert.ok(folded < -35, `${image} Hz comes back at ${folded} dB`);
  }
});

test('a write in the middle of a sample counts for the part of it that is left', () => {
  const script = (cycle) => [...SET_UP, ...at(1000, [PORT_A, 0x03 | PA3]), ...at(cycle, [PORT_B, 255]), end(5000)];
  const firstStep = (cycle) => digimax(script(cycle)).left.find((level) => level);
  const perSample = BUS_HZ / USB_HZ;
  const early = firstStep(Math.ceil(perSample * 60)), late = firstStep(Math.ceil(perSample * 60 + perSample * 0.75));
  assert.ok(early > 30000 && late > 6000 && late < 9000, `${early}, ${late}`);
});

test('a held level decays as the output capacitor charges', () => {
  const { left } = digimax([...SET_UP, ...at(100, [PORT_A, 0x03 | PA3], [PORT_B, 255]), end(BUS_HZ >> 1)]);
  const timeConstant = 0.04865 * USB_HZ;
  const fallen = left[10 + Math.round(timeConstant)] / left[10];
  assert.ok(Math.abs(fallen - Math.exp(-1)) < 0.01, `${fallen}`);
});

test('the output runs at 48 kHz', () => {
  const { length } = digimax([end(BUS_HZ * 5)]).left;
  assert.ok(length <= USB_HZ * 5 && length > USB_HZ * 5 - 2 * BLOCK, `${length} samples`);
});

test('the sound is the same however late the renderer runs, and when the cycle counter wraps', () => {
  const script = play([userPort(PA3), userPort(PA3 | PA2)]);
  const played = digimax(script);
  const late = digimax(script, { renderEvery: 3000 });
  const stamp = Math.floor(script[script.length >> 1].cycle * CPU_HZ / BUS_HZ);
  const wrapped = digimax(script, { firstStamp: 2 ** 32 - 1 - stamp });
  assert.deepEqual(late.left, played.left.slice(0, late.left.length));
  assert.deepEqual(wrapped, played);
});
