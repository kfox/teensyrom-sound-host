// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import test from 'node:test';
import { BUS_HZ, end, hearsay, read, write } from './lib/bench.mjs';

const CONTROL = 0xDF84, STATUS = 0xDF84, SELECT = 0xDF85, DATA = 0xDF86, DATA_WITH_LOW_BIT = 0xDF87;
const SPEAK_ON_TIMER_1 = 0x44, SPEAK_ON_TIMER_2 = 0x40, LISTEN = 0x04;
const BUSY = 0x80, SYNTHESIS = 0x40, TIMER_1 = 0x20, TIMER_2 = 0x10;
const TYPE = 10, AMPLITUDE = 11, T1 = 12, T2 = 13, SR = 14;
const LISTENING_T1 = 9, LISTENING_T2 = 10, LISTENING_SR = 11, BUFFER_1 = 0x20;
const SILENT = 0, CONSTANT = 1, NOISE = 2, VOICES = [3, 4, 5, 6, 7];
const FULL_LEVEL = 14 << 3, NEGATIVE = 0x80, UNITY_GAIN = 6;

const CHIP_HZ = 3616231;
const WRITE_CYCLES = 200;
const SETTLED = 40000, SECOND = BUS_HZ;

const sha256 = (pcm) => createHash('sha256').update(pcm).digest('hex');
const loudness = (pcm, from = 0, to = pcm.length) => {
  const part = pcm.slice(from, to), mean = part.reduce((sum, s) => sum + s, 0) / part.length;
  return Math.sqrt(part.reduce((sum, s) => sum + (s - mean) ** 2, 0) / part.length);
};
const steady = (pcm) => pcm.slice(4800);
const near = (actual, expected, within, what) => assert.ok(Math.abs(actual - expected) <= within, `${what ?? ''} ${actual}, expected ${expected}`);
const sampleCycles = (sr = 9, stages = 10) => (28 + sr) * stages * BUS_HZ / CHIP_HZ;

const lines = (cycle) => `l ${cycle}`, reset = (cycle) => `x ${cycle}`, timeFlag = (cycle, flag, count) => `t ${cycle} ${flag} ${count}`;

// { coefficients: [K1, K2, ...] as signed bytes, type, gain, level, t1, t2, sr } as the chip's registers.
function registers({ coefficients = [], type = VOICES[0], gain = UNITY_GAIN, level = FULL_LEVEL, t1 = 86, t2 = 200, sr = 9 } = {}) {
  const bytes = new Array(15).fill(0);
  coefficients.forEach((k, n) => { bytes[9 - n] = k & 0xFF; });
  return Object.assign(bytes, { [TYPE]: type << 4 | gain, [AMPLITUDE]: level, [T1]: t1, [T2]: t2, [SR]: sr });
}

const load = (cycle, bytes) => [write(cycle, SELECT, 0), ...bytes.map((byte, n) => write(cycle + (n + 1) * WRITE_CYCLES, DATA, byte))];
const speak = (parameters, { control = SPEAK_ON_TIMER_1, until = SECOND / 2 | 0, then = [], ...options } = {}) =>
  hearsay([write(0, CONTROL, control), ...load(1, registers(parameters)), ...then, end(until)], options);

function strength(pcm, hz) {
  let re = 0, im = 0;
  pcm.forEach((s, n) => { re += s * Math.cos(2 * Math.PI * hz * n / 48000); im += s * Math.sin(2 * Math.PI * hz * n / 48000); });
  return Math.hypot(re, im) / pcm.length;
}

test('an access to $DF40-$DF7F switches the ROM in, and one to $DE00-$DEFF out', () => {
  const { answers } = hearsay([lines(0), read(1, 0xDF40), lines(2), read(3, 0xDE00), lines(4), write(5, 0xDF7F, 0), lines(6), write(7, 0xDEFF, 0), lines(8),
    write(9, 0xDF3F, 0), write(10, 0xDF80, 0), lines(11), write(12, 0xDFC0, 0), lines(13), end(14)]);
  assert.deepEqual(answers, ['high', 'low', 'high', 'low', 'high', 'high', 'high']);
});

test('the chip answers at $DF84-$DF87 alone', () => {
  const { answers } = hearsay([0xDF83, 0xDF84, 0xDF85, 0xDF86, 0xDF87, 0xDF88].map((address, n) => read(n + 1, address)).concat(end(10)));
  assert.equal(answers.length, 4);
});

test('a C64 reset takes the ROM out and silences the chip', () => {
  const { answers, pcm } = speak({}, { then: [read(SETTLED, 0xDF40), lines(SETTLED + 1), reset(SETTLED * 3), lines(SETTLED * 3 + 1)] });
  assert.deepEqual(answers, ['low', 'high']);
  assert.ok(loudness(pcm, 2000, 5000) > 300);
  assert.ok(loudness(pcm, 12000) < 1);
});

test('the status shows whether the chip speaks, and that it is busy until its next sample', () => {
  const { answers } = hearsay([write(1000, CONTROL, 0x40), read(1001, STATUS), read(1000 + 200, STATUS), write(1300, CONTROL, 0), read(1600, STATUS), end(1700)]);
  assert.deepEqual(answers.map((status) => parseInt(status, 16) & (BUSY | SYNTHESIS)), [BUSY | SYNTHESIS, SYNTHESIS, 0]);
});

test('a timer flag lasts until the status is read', () => {
  const { answers } = speak({ t1: 255, t2: 255 }, { then: [0, 1, 2].map((n) => read(SETTLED * 2 + n, STATUS)) });
  assert.deepEqual(answers.map((status) => parseInt(status, 16) & (TIMER_1 | TIMER_2)), [TIMER_1 | TIMER_2, 0, 0]);
});

test('a read of the chip\'s other registers leaves the timer flags set', () => {
  const { answers } = speak({ t1: 255, t2: 255 }, { then: [0xDF85, 0xDF86, 0xDF87, STATUS].map((address, n) => read(SETTLED * 2 + n, address)) });
  assert.equal(parseInt(answers.at(-1), 16) & (TIMER_1 | TIMER_2), TIMER_1 | TIMER_2);
});

test('a timer runs one sample more than its parameter', () => {
  const COUNT = 8;
  for (const [flag, parameters, samples] of [[TIMER_1, { t1: 86 }, 87], [TIMER_1, { t1: 40 }, 41], [TIMER_2, { t2: 120 }, 121]]) {
    const { answers } = speak(parameters, { then: [timeFlag(SETTLED * 2, flag, COUNT)] });
    near(answers.reduce((sum, cycles) => sum + Number(cycles), 0) / COUNT / sampleCycles(), samples, 0.3);
  }
});

test('the sample rate parameter slows the chip', () => {
  const pulse = (parameters) => Number(speak(parameters, { then: [timeFlag(SETTLED * 3, TIMER_1, 1)] }).answers[0]);
  for (const sr of [0, 9, 63]) near(pulse({ sr }) / sampleCycles(sr), 87, 0.6, `rate ${sr}`);
  near(pulse({ sr: 63 | 0xC0 }) / sampleCycles(63), 87, 0.6, 'the top bits');
});

test('a chip that listens takes fewer steps a sample, and has other registers for its timers and sample rate', () => {
  const SR = 45, GAIN_SET_POINT = 0x80;
  const parameters = [[LISTENING_T1, 123], [LISTENING_T2, 61], [BUFFER_1 | LISTENING_SR, GAIN_SET_POINT | SR]];
  const set = parameters.flatMap(([index, value], n) => [write(1 + n * 2 * WRITE_CYCLES, SELECT, index), write(1 + (n * 2 + 1) * WRITE_CYCLES, DATA, value)]);
  for (const [flag, samples] of [[TIMER_1, 124], [TIMER_2, 62]]) {
    const { answers } = hearsay([write(0, CONTROL, LISTEN), ...set, timeFlag(SETTLED * 3, flag, 1), end(SECOND / 2 | 0)]);
    near(Number(answers[0]) / sampleCycles(SR, 8), samples, 0.6);
  }
});

test('new parameters wait for the timer that the control register names', () => {
  const silentAfter = (control, parameters, at) => {
    const then = [write(at, SELECT, TYPE), write(at + 1, DATA, SILENT << 4)];
    const { pcm } = speak({ type: CONSTANT, ...parameters }, { control, then });
    return pcm.findLastIndex((s) => Math.abs(s) > 400) / 48000 * BUS_HZ - at;
  };
  const FADE = 2500, SHORT = 40, LONG = 255;
  const moments = [0, 1, 2, 3, 4, 5, 6, 7].map((n) => SETTLED * 2 + n * 3000);
  for (const [control, parameters] of [[SPEAK_ON_TIMER_1, { t1: SHORT, t2: LONG }], [SPEAK_ON_TIMER_2, { t1: LONG, t2: SHORT }]]) {
    for (const at of moments) assert.ok(silentAfter(control, parameters, at) < (SHORT + 1) * sampleCycles() + FADE, `${control} at ${at}`);
  }
  const waits = moments.map((at) => silentAfter(SPEAK_ON_TIMER_1, { t1: LONG, t2: SHORT }, at));
  assert.ok(Math.max(...waits) > LONG / 2 * sampleCycles(), `${waits}`);
});

test('a write moves on to the next register', () => {
  const inOrder = registers({ coefficients: [-100, 50] });
  const one = (n) => [write(n * 2 * WRITE_CYCLES + 1, SELECT, n), write((n * 2 + 1) * WRITE_CYCLES + 1, DATA, inOrder[n])];
  const oneByOne = hearsay([write(0, CONTROL, SPEAK_ON_TIMER_1), ...inOrder.flatMap((_, n) => one(n)), end(SECOND / 2 | 0)]).pcm;
  near(loudness(steady(oneByOne)) / loudness(steady(speak({ coefficients: [-100, 50] }).pcm)), 1, 0.01);
});

test('only the low four bits select a register', () => {
  const quiet = (select) => loudness(speak({}, { then: [write(SETTLED, SELECT, select), write(SETTLED + 1, DATA, 0)] }).pcm, 12000);
  assert.ok(quiet(0xF0 | AMPLITUDE) < 1);
  assert.ok(quiet(0xF0 | T2) > 300);
});

test('$DF87 adds half a step to a coefficient', () => {
  const K2 = 8, RESONANT_HARMONIC = 22;
  const sharpness = (address, k2) => {
    const { pcm } = speak({ level: 11 << 3 }, { then: [write(SETTLED, SELECT, K2), write(SETTLED + 1, address, k2)] });
    return strength(pcm.slice(12000), CHIP_HZ / 370 / 87 * RESONANT_HARMONIC);
  };
  const [low, half, high] = [sharpness(DATA, 120), sharpness(DATA_WITH_LOW_BIT, 120), sharpness(DATA, 121)];
  assert.ok(Math.min(low, high) < half && half < Math.max(low, high), `${low} ${half} ${high}`);
});

test('the coefficients K1 and K2 place a resonance', () => {
  const RADIUS = 0.97;
  const pitch = CHIP_HZ / 370 / 87;
  for (const harmonic of [5, 9, 20]) {
    const a1 = -2 * RADIUS * Math.cos(2 * Math.PI * harmonic / 87), a2 = RADIUS ** 2;
    const coefficients = [a1 / (1 + a2), a2].map((k) => Math.round(k * 128));
    const gain = (n) => strength(steady(speak({ coefficients, level: 11 << 3 }).pcm), n * pitch) / strength(steady(speak({ level: 11 << 3 }).pcm), n * pitch);
    for (const away of [-3, 3]) assert.ok(gain(harmonic) > 2 * gain(harmonic + away), `harmonic ${harmonic} against ${harmonic + away}`);
  }
});

test('each of the coefficients K3 to K10 echoes the sound after as many samples as its number', () => {
  const pitch = CHIP_HZ / 370 / 87, level = 10 << 3;
  const plain = steady(speak({ level }).pcm);
  for (let number = 3; number <= 10; number++) {
    const coefficients = new Array(10).fill(0).with(number - 1, -115);
    const echoing = steady(speak({ coefficients, level }).pcm);
    const gain = (harmonic) => strength(echoing, harmonic * pitch) / strength(plain, harmonic * pitch);
    assert.ok(gain(Math.round(87 / number)) > 3 * gain(Math.round(87 / number / 2)), `K${number}`);
  }
});

test('each type of excitation has its own sound, and types 0 and 1 none that lasts', () => {
  const sounds = [NOISE, ...VOICES].map((type) => steady(speak({ type }).pcm));
  for (const [n, pcm] of sounds.entries()) assert.ok(loudness(pcm) > 300, `type ${n + NOISE}: ${loudness(pcm)}`);
  assert.equal(new Set(sounds.map(sha256)).size, sounds.length);
  for (const type of [SILENT, CONSTANT]) assert.ok(loudness(steady(speak({ type }).pcm)) < 1);
});

test('the constant excitation takes its sign from the amplitude\'s top bit', () => {
  const last = (level) => speak({ type: CONSTANT, level }).pcm.at(-1);
  near(last(FULL_LEVEL - 8), 16384, 400);
  near(last(FULL_LEVEL - 8 | NEGATIVE), -16384, 400);
  assert.equal(last(0) < 10, true);
});

test('the amplitude\'s top bit turns a voice upside down', () => {
  for (const type of VOICES) {
    const [upright, inverted] = [0, NEGATIVE].map((sign) => steady(speak({ type, level: 12 << 3 | sign }).pcm));
    assert.ok(upright.every((sample, n) => Math.abs(sample + inverted[n]) <= 300), `type ${type}`);
  }
});

test('the amplitude has eight steps an octave, and the gain one', () => {
  const level = (parameters) => speak({ type: CONSTANT, ...parameters }).pcm.at(-1);
  for (const [step, factor] of [[0, 1], [4, 1.5], [7, 1.875]]) near(level({ level: 12 << 3 | step }) / 8192, factor, 0.05);
  near(level({ level: 12 << 3, gain: UNITY_GAIN + 1 }) / 8192, 2, 0.05);
  near(level({ level: 12 << 3, gain: UNITY_GAIN - 2 }) / 8192, 0.25, 0.05);
});

test('what is too loud for the converter wraps around', () => {
  near(speak({ type: CONSTANT, level: 14 << 3 | 4 }).pcm.at(-1), -16384, 400);
});

test('a filter that overflows stays at its limit', () => {
  const INTEGRATES = [-128];
  const { pcm } = speak({ coefficients: INTEGRATES, type: CONSTANT, gain: 0 });
  assert.ok(loudness(pcm.slice(12000)) < 1);
});

test('a write moves on to the next register of a chip that listens too', () => {
  const { answers } = hearsay([write(0, CONTROL, LISTEN), write(1, SELECT, LISTENING_T1), write(1 + WRITE_CYCLES, DATA, 200), write(1 + 2 * WRITE_CYCLES, DATA, 61),
    timeFlag(SETTLED * 3, TIMER_2, 1), end(SECOND / 2 | 0)]);
  near(Number(answers[0]) / sampleCycles(0, 8), 62, 0.6);
});

test('the chip is silent while it listens', () => {
  assert.equal(loudness(speak({}, { control: LISTEN }).pcm), 0);
});

test('what the chip hears reads as silence', () => {
  assert.deepEqual(hearsay([read(1, 0xDF86), read(2, 0xDF87), end(3)]).answers, ['00', '00']);
});

test('the speech keeps its speed and pitch on a PAL C64', () => {
  const pitch = CHIP_HZ / 370 / 87;
  for (const busHz of [BUS_HZ, 985248]) {
    const pcm = steady(speak({}, { busHz }).pcm);
    assert.ok(strength(pcm, pitch * 5) > 20 * strength(pcm, pitch * 5.5));
  }
});

const glide = (options) => speak({ coefficients: [-110, 90, 20] }, {
  then: [...load(SETTLED * 3, registers({ coefficients: [-60, 100], type: NOISE })), ...load(SETTLED * 6, registers({ type: 6, t1: 50 }))], ...options }).pcm;

test('the sound is the same when the renderer runs late, and when the cycle counter wraps', () => {
  assert.equal(sha256(glide({ renderEvery: 50 }).slice(0, 20000)), sha256(glide().slice(0, 20000)));
  assert.equal(sha256(glide({ firstStamp: 2 ** 32 - 60_000_000 }).slice(0, 20000)), sha256(glide().slice(0, 20000)));
});

test('the Hearsay 1000 sounds as it always has', () => {
  assert.equal(sha256(glide()), '9f87bb7e3cfcbeaca769bc00a007a6dfdbd03acf112eee3fa79c2480db81c79e');
});
