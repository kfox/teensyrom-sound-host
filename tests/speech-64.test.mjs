// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import zlib from 'node:zlib';

import { BUS_HZ, prepareS64, speech64, spokenByChip } from './lib/bench.mjs';

const ROM_BYTES = 2048, CARTRIDGE_BYTES = 8192;
const PAL_BUS_HZ = 985248;
const HIGH_VOICE = 0, LOW_VOICE = 1, INTONATION = 0x80;
const SWITCH = 0xA7F0;
const RETURN = 0x0, SET_PAGE = 0x0, SET_MODE = 0x1, CALL = 0xD, JUMP = 0xE, PAUSE = 0xF;
const LOAD_ALL = 0x8, LOAD_E = 0x7, HIGH_BITS_6 = 0x6;

// The chip's program, written first bit first, as [value, width] fields.
const op = (code, argument, ...fields) => [[argument, 4], [code, 4], ...fields];
const highFirst = (value, width) => [Number.parseInt(value.toString(2).padStart(width, '0').split('').reverse().join(''), 2), width];
const to = (code, address) => [highFirst(address >> 8, 4), [code, 4], highFirst(address & 0xFF, 8)];
const HALT = op(RETURN, 0);

const PROGRAM_START = 0x80;   // after 64 jumps

function bytesOf(fields) {
  const bits = fields.flatMap(([value, width]) => Array.from({ length: width }, (_, bit) => (value >> bit) & 1));
  return Array.from({ length: Math.ceil(bits.length / 8) }, (_, n) => bits.slice(n * 8, n * 8 + 8).reduce((sum, bit, at) => sum | bit << at, 0));
}

// A chip whose allophone n speaks programs[n], at 64 bytes from each other.
function chipWith(...programs) {
  const rom = Buffer.alloc(ROM_BYTES);
  programs.forEach((program, n) => {
    const address = PROGRAM_START + n * 64;
    Buffer.from(bytesOf(to(JUMP, address))).copy(rom, n * 2);
    Buffer.from(bytesOf(program)).copy(rom, address);
  });
  return rom;
}

const register = (value) => [value & 0xFF, 8];
const loadAll = (repeats, amplitude, period, coefficients = Array(12).fill(0)) =>
  op(LOAD_ALL, repeats, ...[amplitude, period, ...coefficients].map(register));
const VOWEL_SHAPE = [0x50, -0x50, 0x58, -0x18, 0x40, 0x10, 0, 0, 0, 0, 0, 0];   // formants near 600, 1900 and 3000 Hz
const LOUD = 0x9F, SOFT = 0x5F, NOISE = 0, NOISE_PERIOD = 64;
const vowel = (repeats, period = 90) => loadAll(repeats, LOUD, period, VOWEL_SHAPE);

const say = (cycle, value, voice = HIGH_VOICE) => `s ${cycle} ${voice} ${value}`;
const w = (cycle, value, voice = HIGH_VOICE) => `w ${cycle} ${voice} ${value}`;
const r = (cycle) => `r ${cycle} 0`;
const access = (cycle, address, read = 1) => `a ${cycle} ${address} ${read}`;
const lines = (cycle) => `l ${cycle}`;
const reset = (cycle) => `x ${cycle}`;
const end = (cycle) => `e ${cycle}`;

const cyclesPerSample = (steps) => 312 * 4 / steps;
const sha256 = (samples) => crypto.createHash('sha256').update(Buffer.from(samples.buffer, samples.byteOffset, samples.byteLength)).digest('hex');
const loudness = (pcm, from, to) => Math.sqrt(pcm.subarray(from, to).reduce((sum, s) => sum + s * s, 0) / (to - from));

// How many of its samples the chip takes for allophone 0. While it stands by, the chip looks for
// an address at each pulse of its last sound, whose period the caller gives.
function samplesSpoken(program, lastPeriod, { value = 0, voice = HIGH_VOICE, steps = 14, ...options } = {}) {
  const { answers } = speech64(chipWith(program), [say(0, value, voice), say(0, value, voice), end(BUS_HZ)], options);
  return Number(answers[1]) / cyclesPerSample(steps) - (lastPeriod + 1);
}

const near = (actual, expected, within, what) => assert.ok(Math.abs(actual - expected) <= within, `${what ?? ''} ${actual}, expected ${expected}`);

test('each read of $A7F0 switches the ROM, and no other access does', () => {
  const { answers } = speech64(chipWith(HALT), [lines(0), access(1, SWITCH), lines(2), access(3, SWITCH - 1), access(4, SWITCH + 1), access(5, SWITCH, 0), lines(6),
    access(7, SWITCH), lines(8), end(9)]);
  assert.deepEqual(answers, ['high', 'low', 'low', 'high']);
});

test('a C64 reset takes the ROM out', () => {
  assert.deepEqual(speech64(chipWith(HALT), [access(1, SWITCH), reset(2), lines(3), end(4)]).answers, ['high']);
});

test('the chip stands by until it is given an allophone, and again after it', () => {
  const long = 10 * 91 * cyclesPerSample(14);
  const { answers } = speech64(chipWith([...vowel(10), ...HALT]), [r(10), w(20, 0), r(21), r(Math.round(long / 2)), r(Math.round(long * 1.2)), end(BUS_HZ / 2 | 0)]);
  assert.deepEqual(answers, ['80', '00', '00', '80']);
});

test('one allophone waits for the one before it, and a third is lost', () => {
  const speak = (...values) => speech64(chipWith([...vowel(10), ...HALT], [...loadAll(10, LOUD, 40), ...HALT], [...loadAll(10, LOUD, 200), ...HALT]),
    [w(0, 0), ...values.map((value, n) => w(20000 + n * 100, value)), end(BUS_HZ / 2 | 0)]).pcm;
  assert.equal(sha256(speak(1, 2)), sha256(speak(1)));
  assert.notEqual(sha256(speak(2)), sha256(speak(1)));
});

test('a pulse, a cycle of noise and a pause last one sample more than their period', () => {
  near(samplesSpoken([...loadAll(5, LOUD, 90), ...HALT], 90), 5 * 91, 2, 'pulses');
  near(samplesSpoken([...loadAll(5, LOUD, NOISE), ...HALT], NOISE_PERIOD), 5 * 65, 2, 'noise');
  near(samplesSpoken([...op(PAUSE, 5), ...HALT], 64), 5 * 65, 2, 'pause');
});

test('the address and the intonation bit pick the chip\'s clock', () => {
  for (const [voice, value, steps] of [[HIGH_VOICE, 0, 14], [HIGH_VOICE, INTONATION, 15], [LOW_VOICE, 0, 10], [LOW_VOICE, INTONATION, 11]]) {
    near(samplesSpoken([...vowel(15), ...HALT], 90, { voice, value, steps }), 15 * 91, 2, `${steps} steps`);
  }
});

test('bits 1-7 of the address and bit 6 of the value do nothing', () => {
  const rom = chipWith([...vowel(5), ...HALT], [...vowel(15), ...HALT]);
  const spoken = (address, value) => sha256(speech64(rom, [w(0, value, address), end(BUS_HZ / 2 | 0)]).pcm);
  assert.equal(spoken(0xFE, 0x41), spoken(HIGH_VOICE, 1));
  assert.equal(spoken(0xFF, 0x41), spoken(LOW_VOICE, 1));
});

test('a C64 reset cuts the speech off', () => {
  const { answers, pcm } = speech64(chipWith([...vowel(15), ...HALT]), [w(0, 0), r(50000), reset(50001), r(60000), end(BUS_HZ / 4 | 0)]);
  assert.deepEqual(answers, ['00', '80']);
  assert.ok(loudness(pcm, 500, 2000) > 300);
  assert.ok(loudness(pcm, 3500, 5000) < 1);
});

test('on a PAL C64 the speech takes as many bus cycles, and so sounds lower', () => {
  near(samplesSpoken([...vowel(15), ...HALT], 90, { busHz: PAL_BUS_HZ }), 15 * 91, 2);
  const seconds = (busHz) => speech64(chipWith([...vowel(15), ...HALT]), [w(0, 0), end(busHz)], { busHz }).pcm.findLastIndex((s) => Math.abs(s) > 20) / 48000;
  near(seconds(PAL_BUS_HZ) / seconds(BUS_HZ), BUS_HZ / PAL_BUS_HZ, 0.005);
});

test('a mode sets the high bits of the next repeat count, and of no other', () => {
  near(samplesSpoken([...op(SET_MODE, 1), ...loadAll(2, LOUD, 30), ...loadAll(3, LOUD, 30), ...HALT], 30), (18 + 3) * 31, 2);
});

test('a block with no repeats is passed over without its data', () => {
  near(samplesSpoken([...op(LOAD_ALL, 0), ...loadAll(4, LOUD, 30), ...HALT], 30), 4 * 31, 2);
});

test('a subroutine returns to the next whole byte after its call', () => {
  const rom = chipWith([...op(SET_MODE, 0), ...to(CALL, 0x400), ...loadAll(4, LOUD, 30), ...HALT]);
  Buffer.from(bytesOf([...op(PAUSE, 3), ...HALT])).copy(rom, 0x400);
  const { answers } = speech64(rom, [say(0, 0), say(0, 0), end(BUS_HZ)]);
  near(Number(answers[1]) / cyclesPerSample(14) - 31, 3 * 65 + 4 * 31, 2);
});

test('a page moves the jumps after it, and there is nothing outside the ROM', () => {
  const inPage = (argument) => {
    const rom = chipWith([...op(SET_PAGE, argument), ...to(JUMP, 0x400)]);
    Buffer.from(bytesOf([...vowel(5), ...HALT])).copy(rom, 0x400);
    return loudness(speech64(rom, [w(0, 0), end(BUS_HZ / 4 | 0)]).pcm, 0, 2000);
  };
  assert.ok(inPage(highFirst(1, 4)[0]) > 300);
  assert.equal(inPage(highFirst(2, 4)[0]), 0);
});

test('opcode 6 clears the last stage in mode 0, and keeps the low bits it does not load', () => {
  const after = (last, f3) => {
    const before = [...VOWEL_SHAPE.slice(0, 7), f3, 0, 0, ...last];
    return sha256(spokenByChip(chipWith([...loadAll(1, 0, 60, before), ...op(SET_MODE, 0), ...op(HIGH_BITS_6, 3, [0x27, 6], [5, 6], [9, 6]), ...HALT])));
  };
  assert.equal(after([0x50, 0x30], 0), after([0, 0], 0));
  assert.notEqual(after([0, 0], 3), after([0, 0], 0));
});

const glide = (period, step) => op(0x4, 4, [0x3F, 6], [period, 8], ...[3, 5, 3, 5, 3, 5, 4, 6, 7, 6].map((width) => [0, width]), [0, 5], [step, 5]);

test('the period glides from pulse to pulse', () => {
  near(samplesSpoken([...glide(40, 10), ...HALT], 80), 41 + 51 + 61 + 71, 2);
});

test('a glide ends with its allophone, before the period reaches that of noise', () => {
  const { pcm } = speech64(chipWith([...glide(128, 16), ...HALT]), [w(0, 0), end(BUS_HZ)]);
  assert.ok(loudness(pcm, 0, 2000) > 50, `${loudness(pcm, 0, 2000)}`);
  assert.ok(loudness(pcm, 6000, 40000) < 1, `${loudness(pcm, 6000, 40000)}`);
});

test('silence follows a vowel', () => {
  const { pcm } = speech64(chipWith([...vowel(8), ...HALT]), [w(0, 0), end(BUS_HZ / 2 | 0)]);
  assert.ok(loudness(pcm, 500, 3000) > 300, `${loudness(pcm, 500, 3000)}`);
  assert.ok(loudness(pcm, 6000, 20000) < 1);
});

test('the sound is the same however late the renderer runs, and when the cycle counter wraps', () => {
  const spoken = (options) => {
    const { pcm } = speech64(chipWith([...vowel(12), ...loadAll(6, LOUD, NOISE), ...HALT]), [w(0, 0), end(BUS_HZ / 2 | 0)], options);
    const starts = pcm.findIndex((s) => s !== 0);
    return sha256(pcm.slice(starts, starts + 12000));
  };
  assert.equal(spoken({ renderEvery: 1000 }), spoken());
  assert.equal(spoken({ firstStamp: 2 ** 32 - 60_000_000 }), spoken());
});

test('the Speech 64 sounds as it always has', () => {
  const spoken = [...vowel(12), ...loadAll(6, SOFT, NOISE, VOWEL_SHAPE), ...op(PAUSE, 3), ...HALT];
  const { pcm } = speech64(chipWith(spoken), [say(0, 0), say(0, INTONATION), say(0, 0, LOW_VOICE), say(0, INTONATION, LOW_VOICE), end(BUS_HZ)]);
  assert.equal(sha256(pcm), '26f67a9657bbf492bd388f56a80cb816436f25536f9615828d62a5e7d011d6bd');
});

// The widths of each block's fields, by opcode and mode, from the SP0256's instruction set.
const WIDTHS = {
  0x2: [[6, 8, 4, 6, 7, 6], [6, 8, 4, 6, 7, 6, 8, 8], [6, 8, 6, 7, 8, 8], [6, 8, 6, 7, 8, 8, 8, 8]],
  0x3: [[6, 8, 3, 5, 3, 5, 3, 5, 4, 6, 7, 6], [6, 8, 3, 5, 3, 5, 3, 5, 4, 6, 7, 6, 8, 8],
    [6, 8, 6, 6, 6, 6, 6, 6, 6, 7, 8, 8], [6, 8, 6, 6, 6, 6, 6, 6, 6, 7, 8, 8, 8, 8]],
  0x5: [[6, 5, 5, 5], [6, 5, 5, 5], [6, 6, 6, 6], [6, 6, 6, 6]],
  0x6: [[6, 6, 6], [6, 6, 6, 8], [6, 7, 8], [6, 7, 8, 8]],
  [LOAD_E]: [[6, 8], [6, 8], [6, 8], [6, 8]],
  [LOAD_ALL]: [Array(14).fill(8), Array(16).fill(8), Array(14).fill(8), Array(16).fill(8)],
  0x9: [[4, 5, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4], [4, 5, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 5, 5],
    [4, 5, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5], [4, 5, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5]],
  0xA: [[6, 8, 5, 5, 5], [6, 8, 5, 5, 5], [6, 8, 6, 6, 6], [6, 8, 6, 6, 6]],
  0xB: [[4, 5, 3, 4, 4, 4], [4, 5, 3, 4, 4, 4, 5, 5], [4, 5, 4, 5, 5, 5], [4, 5, 4, 5, 5, 5, 5, 5]],
  0xC: [[6, 8, 5, 5, 5, 5, 5], [6, 8, 5, 5, 5, 5, 5], [6, 8, 6, 6, 6, 5, 5], [6, 8, 6, 6, 6, 5, 5]],
};
WIDTHS[0x4] = WIDTHS[0x3].map((widths) => [...widths, 5, 5]);

const MODE_ARGUMENT = [0, 8, 4, 12];
const pattern = (width, n) => [(n * 37 + 11) & ((1 << width) - 1), width];

test('every block reads as many bits as its opcode and mode say, and sounds as it always has', () => {
  const sounds = crypto.createHash('sha256');
  const next = loadAll(3, LOUD, 100, VOWEL_SHAPE);
  const nextAlone = spokenByChip(chipWith([...next, ...HALT])).slice(-3 * 101);
  for (const [code, modes] of Object.entries(WIDTHS)) {
    modes.forEach((widths, mode) => {
      const block = op(Number(code), 2, ...widths.map(pattern));
      const pcm = spokenByChip(chipWith([...vowel(1, 60), ...op(SET_MODE, MODE_ARGUMENT[mode]), ...block, ...op(SET_MODE, 0), ...next, ...HALT]));
      assert.deepEqual(pcm.slice(-3 * 101), nextAlone, `opcode ${code} mode ${mode}`);
      sounds.update(sha256(pcm));
    });
  }
  assert.equal(sounds.digest('hex'), '8f591c84629798b9d83637534a64e9a592842edd026ef157c4e27a8f0b5dbb2d');
});

const reverseBits = (bytes) => Buffer.from(bytes.map((byte) => highFirst(byte, 8)[0]));
const LOWEST_FIRST_CRC = 0xB504AC15, HIGHEST_FIRST_CRC = 0xDF8DE0B0;

// Data of the test's own with both of the real chip's checksums: CRC-32 is linear, so eight bytes settle it.
function chipWithRealChecksums() {
  const rom = Buffer.from(Array.from({ length: ROM_BYTES }, (_, n) => (n * 73) & 0xFF));
  const at = ROM_BYTES - 8;
  const miss = () => (BigInt((zlib.crc32(rom) ^ LOWEST_FIRST_CRC) >>> 0) << 32n) | BigInt((zlib.crc32(reverseBits(rom)) ^ HIGHEST_FIRST_CRC) >>> 0);
  const flip = (bit) => { rom[at + (bit >> 3)] ^= 1 << (bit & 7); };
  let wanted = miss();
  const before = wanted, rows = [];
  for (let bit = 0; bit < 64; bit++) {
    flip(bit);
    let [effect, flips] = [miss() ^ before, 1n << BigInt(bit)];
    flip(bit);
    for (const row of rows) if (effect & row.top) [effect, flips] = [effect ^ row.effect, flips ^ row.flips];
    if (effect) rows.push({ effect, flips, top: 1n << BigInt(effect.toString(2).length - 1) });
  }
  let flips = 0n;
  for (const row of rows.sort((a, b) => (a.top < b.top ? 1 : -1))) if (wanted & row.top) [wanted, flips] = [wanted ^ row.effect, flips ^ row.flips];
  for (let bit = 0; bit < 64; bit++) if (flips >> BigInt(bit) & 1n) flip(bit);
  assert.equal(miss(), 0n);
  return rom;
}

test('a dump of the chip is taken with its bits in either order, and nothing else is', () => {
  const chip = chipWithRealChecksums(), cartridge = Buffer.alloc(CARTRIDGE_BYTES, 0x58);
  const wanted = Buffer.concat([cartridge, chip]);
  for (const dump of [chip, reverseBits(chip)]) {
    const { taken, prepared } = prepareS64(Buffer.concat([cartridge, dump]));
    assert.ok(taken);
    assert.deepEqual(prepared, wanted);
  }
  assert.equal(prepareS64(Buffer.concat([chip, cartridge])).taken, false);
});
