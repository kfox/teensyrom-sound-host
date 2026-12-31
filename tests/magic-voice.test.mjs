// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

import { BUS_HZ, magicVoice } from './lib/bench.mjs';

const PORT_A = 0x80, PORT_B = 0x81, PORT_C = 0x82, DIRECTION_A = 0x83, DIRECTION_B = 0x84, MASK = 0x85, CONTROL = 0x86, INTERRUPTS = 0x87;
const SHIFT_IN = 0x10, COMMAND_WRITE = 0x10, PORT_B_IDLE = 0x20;
const NOP = 0, START = 1, STOP = 2, LOAD_ADDRESS = 3, AUDIO_ON = 4, SPEED = 5, CONDITION_1 = 6, CONDITION_2 = 7;
const POWER_DOWN = 9, AUDIO_OFF = 10, POWER_UP = 11;
const LOSS = 4, TRIANGLE = 8, EIGHT_STAGES = 1, SHORT_FRAME = 4, FRAME_96 = 8, NORMAL_SPEED = 4;
const END_OF_SPEECH = 0x04, READY = 0x08;
const MANUAL_LINES = 0xE5;   // /GAME and /EXROM high, interrupts on, a rising FIFO-ready line interrupts
const FRAME_CYCLES = BUS_HZ / 50, NIBBLE_CYCLES = BUS_HZ / 8000;
const FIFO_NIBBLES = 16;

const w = (cycle, address, value) => `w ${Math.round(cycle)} ${address} ${value}`;
const r = (cycle, address) => `r ${Math.round(cycle)} ${address}`;
const lines = (cycle) => `l ${Math.round(cycle)}`;
const romAt = (cycle, address) => `m ${Math.round(cycle)} ${address}`;
const feed = (cycle, nibbles) => `f ${Math.round(cycle)} ${nibbles}`;
const end = (cycle) => `e ${Math.round(cycle)}`;

// What the module's start-up code leaves behind.
const SET_UP = [w(0, PORT_B, 0xE9), w(4, DIRECTION_B, 0x7F), w(8, PORT_B, 0xF9), w(12, PORT_B, 0xAB), w(16, PORT_B, 0xBB),
  w(20, DIRECTION_A, 0x1F), w(24, CONTROL, MANUAL_LINES)];

const command = (cycle, nibble) => [w(cycle, PORT_B, PORT_B_IDLE | nibble), w(cycle + 6, PORT_B, PORT_B_IDLE | COMMAND_WRITE | nibble)];
const commands = (cycle, ...nibbles) => nibbles.flatMap((nibble, n) => command(cycle + n * 40, nibble));
const push = (cycle, nibble) => [w(cycle, PORT_A, nibble), w(cycle + 4, PORT_A, nibble | SHIFT_IN)];

const prepare = (cycle, { condition1 = 0, condition2 = FRAME_96, speed = NORMAL_SPEED } = {}) =>
  commands(cycle, STOP, AUDIO_OFF, AUDIO_ON, SPEED, speed, CONDITION_1, condition1, CONDITION_2, condition2);

// Parameters go out least significant bit first, and nibbles too.
function nibblesOf(fields) {
  const bits = fields.flatMap(([value, width]) => Array.from({ length: width }, (_, bit) => (value >> bit) & 1));
  while (bits.length % 4) bits.push(0);
  return Array.from({ length: bits.length / 4 }, (_, n) => bits.slice(n * 4, n * 4 + 4).reduce((sum, bit, at) => sum | bit << at, 0).toString(16)).join('');
}

const WIDTHS_96 = [7, 7, 10, 10, 10, 8, 8, 8, 7, 7, 7, 7];
const WIDTHS_48 = [6, 6, 7, 5, 5, 4, 4, 4, 4, 3];
const frame = (widths) => (...values) => values.map((value, n) => [value, widths[n]]);
const frame96 = frame(WIDTHS_96), frame48 = frame(WIDTHS_48);
const END_96 = [[0, 7], [1, 1]], SILENCE_96 = [[0, 7], [0, 1]], END_48 = [[63, 6]];

const VOWEL = frame96(100, 50, 0x34D, 0x004, 0x316, 0x13, 0x1E, 0x4B, 0x7C, 0x02, 0x7A, 0x7D);
const HISS = frame96(100, 0, 0x120, 0x3C0, 0x020, 0x10);
const WORD = [...SILENCE_96, ...VOWEL, ...VOWEL, ...HISS, ...VOWEL, ...END_96];

const LONG_WORD = [...Array(8).fill(VOWEL).flat(), ...END_96];

const FIRST = 400;
const MID_WORD = FIRST + 1200 + 4 * FRAME_CYCLES;
const say = (fields, options) => [...SET_UP, ...prepare(FIRST, options), feed(FIRST + 400, nibblesOf(fields)), ...command(FIRST + 1200, START)];
const loudness = (pcm, from, to) => Math.sqrt(pcm.subarray(from, to).reduce((sum, s) => sum + s * s, 0) / (to - from));
const at = (seconds) => Math.round(seconds * 48000);
const sha256 = (samples) => crypto.createHash('sha256').update(Buffer.from(samples.buffer, samples.byteOffset, samples.byteLength)).digest('hex');

test('after a reset the module\'s ROM is in place, and stays until its software lets go', () => {
  const { answers } = magicVoice([lines(0), ...SET_UP.slice(0, 5), w(18, CONTROL, 0xF5), lines(19), w(20, CONTROL, 0xE5), lines(21), end(30)]);
  // The start-up code reads its ROM with $F5 and writes the RAM below with $E5.
  assert.deepEqual(answers, ['game', '-', '-']);
  const copying = magicVoice([...SET_UP.slice(0, 3), w(18, CONTROL, 0xF5), lines(19), w(20, CONTROL, 0xE5), lines(21), w(22, CONTROL, 0xF5), lines(23),
    w(24, PORT_B, 0xAB), lines(25), end(30)]);
  assert.deepEqual(copying.answers, ['game', '-', 'game', '-']);
});

test('a C64 reset brings the ROM back and silences the word', () => {
  const { answers, pcm } = magicVoice([...say([...VOWEL, ...VOWEL, ...VOWEL, ...VOWEL, ...VOWEL, ...VOWEL]), lines(FRAME_CYCLES * 4),
    `x ${Math.round(FRAME_CYCLES * 4) + 1}`, lines(FRAME_CYCLES * 4 + 2), end(BUS_HZ / 2)]);
  assert.deepEqual(answers, ['-', 'game']);
  assert.ok(loudness(pcm, at(0.06), at(0.08)) > 500);
  assert.ok(loudness(pcm, at(0.1), at(0.45)) < 5);
});

test('the control register drives /EXROM', () => {
  const { answers } = magicVoice([...SET_UP, w(100, CONTROL, 0xA5), lines(101), w(102, CONTROL, 0xE5), lines(103), end(110)]);
  assert.deepEqual(answers, ['exrom', '-']);
});

test('without interrupts, port C drives /GAME and /EXROM', () => {
  const { answers } = magicVoice([...SET_UP, w(100, PORT_B, 0xFB), w(101, CONTROL, 0), w(102, MASK, 0xC0), w(103, PORT_C, 0xC0), lines(104), r(105, PORT_C),
    w(106, PORT_C, 0x80), lines(107), w(108, PORT_C, 0), lines(109), r(110, PORT_C), end(120)]);
  assert.deepEqual(answers, ['game', 'FF', '-', 'exrom', '3F']);
});

test('the lines rest high while the control register leaves them to the handshake', () => {
  const { answers } = magicVoice([...SET_UP, w(100, PORT_B, 0xFB), w(101, CONTROL, 0x01), lines(102), end(110)]);
  assert.deepEqual(answers, ['game']);
});

test('the module answers the upper half of IO2, and its ROM $A000-$BFFF and $E000-$FFFF', () => {
  const { answers } = magicVoice([...SET_UP, w(100, CONTROL & 0x7F, 0), r(101, CONTROL), r(102, CONTROL & 0x7F),
    ...[0x9FFF, 0xA000, 0xBFFF, 0xC000, 0xDFFF, 0xE000, 0xFFFF].map((address, n) => romAt(110 + n, address)), end(120)]);
  assert.deepEqual(answers, ['E5', '-', '-', '0000', '1FFF', '-', '-', '2000', '3FFF']);
});

test('the direction and control registers read back', () => {
  const { answers } = magicVoice([...SET_UP, w(90, MASK, 0x0C), r(100, DIRECTION_A), r(101, DIRECTION_B), r(102, MASK), r(103, CONTROL), end(110)]);
  assert.deepEqual(answers, ['1F', '7F', '0C', 'E5']);
});

test('with no cartridge in the module, its pins read high', () => {
  const { answers } = magicVoice([...SET_UP, r(100, PORT_A), r(101, PORT_B), end(110)]);
  assert.equal(parseInt(answers[0], 16) & 0xE0, 0xE0);
  assert.equal(parseInt(answers[1], 16) & 0x80, 0x80);
});

test('the FIFO takes 16 nibbles, and switching the audio off empties it', () => {
  const fill = Array.from({ length: FIFO_NIBBLES }, (_, n) => n);
  const { answers } = magicVoice([...SET_UP, ...fill.slice(1).flatMap((n) => push(100 + n * 20, n)), r(500, PORT_A), ...push(510, 0), r(520, PORT_A),
    ...command(530, AUDIO_OFF), r(540, PORT_A), end(600)]);
  assert.deepEqual(answers.map((byte) => parseInt(byte, 16) >> 7), [1, 0, 1]);
});

test('a nibble pushed into a full FIFO is lost', () => {
  const start = FIRST + 1200, word = nibblesOf(END_96).padEnd(FIFO_NIBBLES, '0');
  const { answers } = magicVoice([...SET_UP, ...prepare(FIRST), ...[...word, 'f'].flatMap((nibble, n) => push(FIRST + 400 + n * 20, parseInt(nibble, 16))),
    ...command(start, START), r(start + 1.2 * FRAME_CYCLES, PORT_A), end(start + 2 * FRAME_CYCLES)]);
  assert.equal((parseInt(answers[0], 16) >> 6) & 1, 0);
});

test('a command or a nibble goes in on the rising edge of its strobe only', () => {
  const nearlyFull = Array.from({ length: FIFO_NIBBLES - 1 }, (_, n) => push(100 + n * 20, n)).flat();
  const { answers } = magicVoice([...SET_UP, ...nearlyFull, w(450, PORT_A, SHIFT_IN | 5), r(460, PORT_A), ...push(470, 5), r(480, PORT_A),
    ...command(500, NOP), w(520, PORT_B, PORT_B_IDLE | COMMAND_WRITE | AUDIO_OFF), r(530, PORT_A), end(600)]);
  assert.deepEqual(answers.map((byte) => parseInt(byte, 16) >> 7), [1, 0, 0]);
});

test('powering the chip down and resetting the C64 empty the FIFO', () => {
  const full = Array.from({ length: FIFO_NIBBLES }, (_, n) => push(100 + n * 20, n)).flat();
  const { answers } = magicVoice([...SET_UP, ...full, ...command(500, POWER_DOWN), r(510, PORT_A), end(600)]);
  assert.equal(parseInt(answers[0], 16) >> 7, 1);
  assert.equal(parseInt(magicVoice([...SET_UP, ...full, 'x 500', r(510, PORT_A), end(600)]).answers[0], 16) >> 7, 1);
});

test('a C64 reset forgets a command that still waits for its argument', () => {
  const again = (line) => line.replace(/ \d+/, (cycle) => ` ${Number(cycle) + 200}`);
  const { pcm } = magicVoice([...SET_UP, ...command(100, LOAD_ADDRESS), 'x 150', ...say(LONG_WORD).map(again), end(BUS_HZ / 3)]);
  assert.ok(loudness(pcm, at(0.05), at(0.15)) > 100);
});

test('an audio-off number used as an argument leaves the FIFO alone', () => {
  const { answers } = magicVoice([...SET_UP, ...Array.from({ length: FIFO_NIBBLES }, (_, n) => push(100 + n * 20, n)).flat(),
    ...commands(500, SPEED, AUDIO_OFF, LOAD_ADDRESS, ...Array(5).fill(AUDIO_OFF)), r(900, PORT_A), end(1000)]);
  assert.equal(parseInt(answers[0], 16) >> 7, 0);
});

test('an NMI asks for data when the full FIFO has room again', () => {
  const start = FIRST + 1200, taken = start + FRAME_CYCLES + 2 * NIBBLE_CYCLES;
  const { answers } = magicVoice([...SET_UP, ...prepare(FIRST), ...Array.from({ length: FIFO_NIBBLES }, () => push(FIRST + 400, 5)).flat().map((line, n) =>
    line.replace(/^w \d+/, `w ${FIRST + 400 + n * 4}`)), w(start - 20, PORT_C, 0), w(start - 10, MASK, END_OF_SPEECH | READY), lines(start - 5), ...command(start, START),
    lines(start + FRAME_CYCLES / 2), lines(taken), w(taken + 10, MASK, 0), r(taken + 20, INTERRUPTS), lines(taken + 21), r(taken + 22, INTERRUPTS), end(taken + 100)]);
  assert.deepEqual(answers, ['-', '-', 'nmi', '08', '-', '00']);
});

test('an interrupt that comes in while masked is raised once the mask is lifted', () => {
  const start = FIRST + 1200, late = start + 3 * FRAME_CYCLES;
  const { answers } = magicVoice([...say(END_96), lines(late), w(late + 10, MASK, END_OF_SPEECH), lines(late + 11), end(late + 20)]);
  assert.deepEqual(answers, ['-', 'nmi']);
});

test('the end-of-speech pin interrupts when it falls and not when it rises', () => {
  const low = FIRST + 1200 + 1.5 * FRAME_CYCLES;
  const { answers } = magicVoice([...say(END_96), w(FIRST - 10, PORT_C, 0), r(low, INTERRUPTS), r(low + FRAME_CYCLES, INTERRUPTS), end(low + 1.1 * FRAME_CYCLES)]);
  assert.deepEqual(answers, ['04', '00']);
});

test('a falling FIFO-ready line interrupts when the control register asks for it', () => {
  const full = 100 + (FIFO_NIBBLES - 1) * 20 + 4;
  const { answers } = magicVoice([...SET_UP, w(30, CONTROL, MANUAL_LINES & ~0x04), w(40, MASK, READY),
    ...Array.from({ length: FIFO_NIBBLES }, (_, n) => push(100 + n * 20, n)).flat(), lines(full - 1), lines(full + 1), end(full + 10)]);
  assert.deepEqual(answers, ['-', 'nmi']);
});

test('port C shows the interrupts that came in, and a 0 written there forgets one', () => {
  const late = FIRST + 1200 + 3 * FRAME_CYCLES;
  const { answers } = magicVoice([...say(END_96), w(FIRST - 10, PORT_C, 0), r(late, PORT_C), w(late + 1, MASK, END_OF_SPEECH), r(late + 2, PORT_C),
    w(late + 3, PORT_C, 0xFF & ~END_OF_SPEECH), r(late + 4, INTERRUPTS), r(late + 5, PORT_C), end(late + 20)]);
  assert.deepEqual(answers, ['C4', 'E4', '00', 'C0']);
});

test('the end of a word pulls the end-of-speech pin low for one frame', () => {
  const start = FIRST + 1200, ended = start + FRAME_CYCLES + 3 * NIBBLE_CYCLES;
  const { answers } = magicVoice([...say(END_96), r(start + FRAME_CYCLES / 2, PORT_A), r(ended, PORT_A), r(ended + FRAME_CYCLES * 0.8, PORT_A),
    r(ended + FRAME_CYCLES * 1.1, PORT_A), end(ended + 2 * FRAME_CYCLES)]);
  assert.deepEqual(answers.map((byte) => (parseInt(byte, 16) >> 6) & 1), [1, 0, 0, 1]);
});

test('a word sounds as long as its frames, then stops', () => {
  const { pcm } = magicVoice([...say(WORD), end(BUS_HZ / 2)]);
  assert.ok(Math.abs(pcm.length - 24000) < 20, `${pcm.length} samples`);
  assert.ok(loudness(pcm, 0, at(0.04)) < 5, 'the first frame is silence');
  assert.ok(loudness(pcm, at(0.06), at(0.12)) > 500);
  assert.ok(loudness(pcm, at(0.14), at(0.49)) < 5);
});

test('the sound starts at the cycle count the renderer began with', () => {
  const { pcm } = magicVoice([...SET_UP, end(BUS_HZ / 10)], { firstStamp: 2 ** 32 - 60_000_000 });
  assert.ok(Math.abs(pcm.length - 4800) < 20, `${pcm.length} samples`);
});

test('the pitch parameter is the period in samples at 8 kHz', () => {
  for (const period of [40, 80]) {
    const { pcm } = magicVoice([...say([...Array(20).fill(frame96(100, period, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)).flat(), ...END_96]), end(BUS_HZ / 2)]);
    const steady = pcm.subarray(at(0.1), at(0.35)), lag = period * 6;
    const agreement = (shift) => steady.subarray(shift).reduce((sum, s, n) => sum + s * steady[n], 0);
    for (const other of [lag >> 1, lag - 12, lag + 12]) assert.ok(agreement(lag) > 2 * agreement(other), `period ${period}, lag ${other}`);
  }
});

test('the speed changes how long a word lasts and not its pitch', () => {
  const lasts = (speed) => {
    const { pcm } = magicVoice([...say([...Array(10).fill(VOWEL).flat(), ...END_96], { speed }), end(BUS_HZ)]);
    return pcm.findLastIndex((s) => Math.abs(s) > 50) / 48000;
  };
  const [normal, fast, slow] = [4, 1, 9].map(lasts);
  assert.ok(Math.abs(fast / normal - 0.7) < 0.03 && Math.abs(slow / normal - 1.5) < 0.03, `${fast} ${normal} ${slow}`);
});

test('a word under way ignores another start and new settings', () => {
  const undisturbed = magicVoice([...say(LONG_WORD), end(BUS_HZ / 3)]).pcm;
  const disturbed = magicVoice([...say(LONG_WORD), ...commands(MID_WORD, START, SPEED, 9, CONDITION_1, TRIANGLE, CONDITION_2, 0), end(BUS_HZ / 3)]).pcm;
  assert.equal(sha256(disturbed), sha256(undisturbed));
});

test('stopping the chip and switching its audio off each silence a word', () => {
  for (const silence of [STOP, AUDIO_OFF]) {
    const { pcm } = magicVoice([...say(LONG_WORD), ...command(MID_WORD, silence), end(BUS_HZ / 3)]);
    assert.ok(loudness(pcm, at(0.05), at(0.075)) > 100);
    assert.ok(loudness(pcm, at(0.09), at(0.15)) < 5, `command ${silence}`);
  }
});

test('a word started while the end-of-speech pin is low raises it, and starts on a nibble of its own', () => {
  const start = FIRST + 1200, again = start + 1.3 * FRAME_CYCLES, word = [[0, 1], ...END_48];
  const { answers } = magicVoice([...say(word, { condition2: 0 }), r(again, PORT_A), ...commands(again + 10, STOP, AUDIO_OFF), feed(again + 100, nibblesOf(word)),
    ...command(again + 600, START), r(again + 0.1 * FRAME_CYCLES, PORT_A), r(again + 1.4 * FRAME_CYCLES, PORT_A), end(again + 2 * FRAME_CYCLES)]);
  assert.deepEqual(answers.map((byte) => (parseInt(byte, 16) >> 6) & 1), [0, 1, 0]);
});

test('a powered-down chip falls silent, and takes no command until it is powered up', () => {
  const spoken = (...power) => {
    const again = MID_WORD + 2 * FRAME_CYCLES;
    const { pcm } = magicVoice([...say(LONG_WORD), ...commands(MID_WORD, POWER_DOWN), ...commands(again, ...power), ...prepare(again + 100),
      ...command(again + 600, START), end(BUS_HZ / 3)]);
    return [[0.05, 0.075], [0.09, 0.115], [0.16, 0.2]].map(([from, to]) => loudness(pcm, at(from), at(to)) > 100);
  };
  assert.deepEqual(spoken(NOP), [true, false, false]);
  assert.deepEqual(spoken(POWER_UP), [true, false, true]);
});

test('commands past a full queue are lost, not the ones before them', () => {
  const { pcm } = magicVoice([...say(LONG_WORD), ...commands(FIRST + 1240, ...Array(80).fill(NOP)), end(BUS_HZ / 2)], { renderEvery: 20000 });
  assert.ok(loudness(pcm, at(0.05), at(0.3)) > 100);
});

test('a frame of ones stops the word without an end of speech', () => {
  const start = FIRST + 1200, ones = WIDTHS_96.map((width) => [2 ** width - 1, width]);
  const { pcm, answers } = magicVoice([...say([...VOWEL, ...VOWEL, ...ones, ...VOWEL, ...END_96]),
    ...Array.from({ length: 12 }, (_, n) => r(start + (3.2 + n / 2) * FRAME_CYCLES, PORT_A)), end(BUS_HZ / 4)]);
  assert.ok(answers.every((byte) => parseInt(byte, 16) & 0x40));
  assert.ok(loudness(pcm, at(0.045), at(0.06)) > 100);
  assert.ok(loudness(pcm, at(0.075), at(0.24)) < 5);
});

test('the least energy at pitch 126 is silence', () => {
  const peak = (pitch) => {
    const quiet = frame96(1, pitch, 0x201, 0x1FF, 0, 0, 0, 0, 0, 0, 0, 0);
    return magicVoice([...say([...Array(10).fill(quiet).flat(), ...END_96]), end(BUS_HZ / 3)]).pcm.reduce((max, s) => Math.max(max, Math.abs(s)), 0);
  };
  assert.ok(peak(125) > 0);
  assert.equal(peak(126), 0);
});

test('48-bit frames follow each other without filling up the nibble, after a bit to skip', () => {
  const hiss = frame48(50, 0, 60, 16, 16, 8), vowel = frame48(50, 40, 60, 16, 16, 8, 8, 8, 8, 4);
  const start = FIRST + 1200;
  const { pcm, answers } = magicVoice([...say([[0, 1], ...vowel, ...hiss, ...vowel, ...END_48], { condition2: 0 }), w(start + 100, PORT_C, 0),
    r(start + 3.9 * FRAME_CYCLES, PORT_A), r(start + 4.5 * FRAME_CYCLES, PORT_A), end(BUS_HZ / 4)]);
  assert.deepEqual(answers.map((byte) => (parseInt(byte, 16) >> 6) & 1), [1, 0]);
  assert.ok(loudness(pcm, at(0.03), at(0.08)) > 200);
});

test('a frame waits for data that comes late', () => {
  const whole = nibblesOf([...VOWEL, ...VOWEL, ...VOWEL, ...END_96]), start = FIRST + 1200;
  const { answers } = magicVoice([...SET_UP, ...prepare(FIRST), feed(FIRST + 400, whole.slice(0, 40)), ...command(start, START),
    feed(start + 2.5 * FRAME_CYCLES, whole.slice(40)), r(start + 3.9 * FRAME_CYCLES, PORT_A), r(start + 4.5 * FRAME_CYCLES, PORT_A), end(BUS_HZ / 4)]);
  assert.deepEqual(answers.map((byte) => (parseInt(byte, 16) >> 6) & 1), [1, 0]);
});

test('a frame whose data comes more than a frame late is still put together whole', () => {
  const whole = nibblesOf([...VOWEL, ...VOWEL, ...VOWEL, ...END_96]), start = FIRST + 1200;
  const { answers } = magicVoice([...SET_UP, ...prepare(FIRST), feed(FIRST + 400, whole.slice(0, 40)), ...command(start, START),
    feed(start + 4.5 * FRAME_CYCLES, whole.slice(40)), r(start + 5.9 * FRAME_CYCLES, PORT_A), r(start + 6.5 * FRAME_CYCLES, PORT_A), end(BUS_HZ / 4)]);
  assert.deepEqual(answers.map((byte) => (parseInt(byte, 16) >> 6) & 1), [1, 0]);
});

test('the sound is the same however late the renderer runs, and when the cycle counter wraps', () => {
  const word = (options) => {
    const { pcm } = magicVoice([...say(WORD), end(BUS_HZ / 2)], options);
    const starts = pcm.findIndex((s) => s !== 0);   // a late start command moves the whole word
    return sha256(pcm.slice(starts, starts + at(0.4)));
  };
  assert.equal(word({ renderEvery: 1000 }), word());
  assert.equal(word({ firstStamp: 2 ** 32 - 60_000_000 }), word());
});

test('the Magic Voice sounds as it always has', () => {
  assert.equal(sha256(magicVoice([...say(WORD), end(BUS_HZ / 2)]).pcm), '944a4e8e276fecf996f33abdcf6d3fbc414534fa70ea44033d210cdf9223b3b5');
});

test('each condition changes the sound, as it always has', () => {
  for (const [options, hash] of [
    [{ condition1: TRIANGLE }, 'b9912a12828ac5faf1037d3e967eb496700ea8ff329ee41ce97d1890895b31a9'],
    [{ condition1: LOSS }, '169a19ee65a75f9c5db71933dfb604394d64c8a5e671213f3cb1c3f22c4042c9'],
    [{ condition2: FRAME_96 | EIGHT_STAGES }, 'fe860a622e69c77a1fad8ec53fbbf2b33a5af086d0f1ab020864153e5ecbcf88'],
    [{ condition2: FRAME_96 | SHORT_FRAME }, 'c3589f723d8a62a5614376157a23e2142bfa85ebdfbce198c32f50a86f5e449b'],
  ]) assert.equal(sha256(magicVoice([...say(WORD, options), end(BUS_HZ / 2)]).pcm), hash, JSON.stringify(options));
});
