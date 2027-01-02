// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';

import { midiSynth } from './lib/bench.mjs';

const NOTE_OFF = 0x80, NOTE_ON = 0x90, CONTROL = 0xB0, PROGRAM = 0xC0, BEND = 0xE0;
const VOLUME = 7, SUSTAIN = 64, RESET_CONTROLLERS = 121, PERCUSSION = 10;
const CHIP_HZ = 3579545 / 72, MS = 1000, SECOND = 1000 * MS;
const VOICES = 9, KEY_ON = 0x20, SILENT = 63;
const ORGAN = 16, ETHNIC = 104, CRASH = 49, SNARE = 38;
const DRUMS = [...Array.from({ length: 18 }, (_, n) => 35 + n), 55, 57, 59];
const HIGHEST_HZ = 1023 * CHIP_HZ / 2 ** 13;

const on = (us, note, velocity = 127, channel = 1) => ({ us, midi: [NOTE_ON, channel, note, velocity] });
const off = (us, note, channel = 1) => ({ us, midi: [NOTE_OFF, channel, note, 0] });
const control = (us, number, value, channel = 1) => ({ us, midi: [CONTROL, channel, number, value] });
const program = (us, number, channel = 1) => ({ us, midi: [PROGRAM, channel, number, 0] });
const bend = (us, amount, channel = 1) => ({ us, midi: [BEND, channel, (amount + 8192) & 0x7F, (amount + 8192) >> 7] });
const unplug = (us) => ({ us, midi: [0, 0, 0, 0] });
const hzOf = (note) => 440 * 2 ** ((note - 69) / 12);

// What the chip's nine voices are set to after the writes up to a time.
function voicesAt(writes, us = Infinity) {
  const registers = new Uint8Array(256);
  for (const w of writes) if (w.us <= us) registers[w.register] = w.value;
  return Array.from({ length: VOICES }, (_, v) => {
    const high = registers[0xB0 + v], carrier = 3 + Math.floor(v / 3) * 8 + v % 3;
    return {
      on: (high & KEY_ON) !== 0,
      hz: (registers[0xA0 + v] | (high & 3) << 8) * CHIP_HZ / 2 ** (20 - (high >> 2 & 7)),
      softer: registers[0x40 + carrier] & 0x3F,
      modulator: registers[0x40 + carrier - 3] & 0x3F,
      additive: (registers[0xC0 + v] & 1) !== 0,
      wave: registers[0xE0 + carrier - 3],
    };
  });
}
const soundingAt = (writes, us) => voicesAt(writes, us).filter((voice) => voice.on);
const notesAt = (writes, us) => soundingAt(writes, us).map(({ hz }) => Math.round(69 + 12 * Math.log2(hz / 440))).sort((a, b) => a - b);
const cents = (hz, wanted) => 1200 * Math.log2(hz / wanted);
const assertPitch = (hz, wanted) => assert.ok(Math.abs(cents(hz, wanted)) < 4, `${hz} Hz for ${wanted} Hz`);

function levelAt(pcm, hz, from, samples = 8192) {
  let sine = 0, cosine = 0;
  for (let n = 0; n < samples; n++) {
    const window = 1 - Math.cos(2 * Math.PI * n / samples), y = pcm[from + n] * window;
    sine += y * Math.sin(2 * Math.PI * hz * n / CHIP_HZ);
    cosine += y * Math.cos(2 * Math.PI * hz * n / CHIP_HZ);
  }
  return 2 * Math.hypot(sine, cosine) / samples;
}
const loudest = (pcm, from, to) => pcm.subarray(from * CHIP_HZ / SECOND, to * CHIP_HZ / SECOND).reduce((peak, s) => Math.max(peak, Math.abs(s)), 0);

test('every note that the chip can reach is in tune', () => {
  for (let note = 21; note <= 108; note++) {
    const [voice] = soundingAt(midiSynth([on(0, note)]).writes);
    assertPitch(voice.hz, hzOf(note));
  }
});

test('a note above the chip\'s range plays at the top of it', () => {
  const [voice] = soundingAt(midiSynth([on(0, 127)]).writes);
  assertPitch(voice.hz, HIGHEST_HZ);
});

test('a note sounds at its pitch, and stops when it is released', () => {
  const { pcm } = midiSynth([program(0, ORGAN), on(0, 69), off(500 * MS, 69), off(SECOND, 0)]);
  assert.ok(levelAt(pcm, 440, 5000) > 10 * levelAt(pcm, 466.16, 5000));
  assert.ok(loudest(pcm, 100 * MS, 400 * MS) > 1000);
  assert.ok(loudest(pcm, 900 * MS, 990 * MS) < 10);
});

test('nine notes sound together, and a tenth takes the place of the oldest', () => {
  const nine = [40, 44, 47, 52, 56, 59, 64, 68, 71];
  const script = nine.map((note, n) => on(n * MS, note));
  assert.deepEqual(notesAt(midiSynth(script).writes), nine);
  assert.deepEqual(notesAt(midiSynth([...script, on(20 * MS, 76)]).writes), [...nine.slice(1), 76]);
});

test('a new note takes the oldest voice that is released, and leaves the held ones', () => {
  const held = Array.from({ length: 7 }, (_, n) => 50 + n);
  const script = [on(0, 40), on(1 * MS, 41), ...held.map((note, n) => on((2 + n) * MS, note)), off(20 * MS, 40), off(21 * MS, 41)];
  const { writes } = midiSynth([...script, on(30 * MS, 80)]);
  assert.deepEqual(notesAt(writes), [...held, 80]);
  assertPitch(voicesAt(writes)[0].hz, hzOf(80));
  assertPitch(voicesAt(writes)[1].hz, hzOf(41));
});

test('a released voice is taken before a held one that is older', () => {
  const ten = Array.from({ length: 10 }, (_, n) => 50 + n);
  const script = [...ten.map((note, n) => on(n * MS, note)), off(20 * MS, 59), on(30 * MS, 80)];
  assert.deepEqual(notesAt(midiSynth(script).writes), [...ten.slice(1, 9), 80]);
});

test('a note struck again restarts on its own voice', () => {
  const { writes } = midiSynth([on(0, 60), on(10 * MS, 60)]);
  const keys = writes.filter(({ us, register }) => us === 10 * MS && register === 0xB0).map(({ value }) => (value & KEY_ON) !== 0);
  assert.deepEqual(keys, [false, true]);
  assert.deepEqual(notesAt(writes), [60]);
});

test('the same note on two channels takes two voices, each released by its own channel', () => {
  const { writes } = midiSynth([on(0, 60), on(0, 60, 127, 2), off(10 * MS, 60, 2)]);
  assert.deepEqual(notesAt(writes, 5 * MS), [60, 60]);
  assert.deepEqual(notesAt(writes), [60]);
});

test('the pedal keeps released notes sounding', () => {
  const { writes } = midiSynth([control(0, SUSTAIN, 127), on(0, 60), off(10 * MS, 60), control(20 * MS, SUSTAIN, 0)]);
  assert.deepEqual(notesAt(writes, 15 * MS), [60]);
  assert.deepEqual(notesAt(writes), []);
});

test('pitch bend reaches two semitones, on its own channel only, for notes sounding and to come', () => {
  for (const [amount, semitones] of [[8191, 2], [-8192, -2], [4096, 1]]) {
    const { writes } = midiSynth([on(0, 60), on(0, 60, 127, 2), bend(10 * MS, amount), on(20 * MS, 72)]);
    const [first, other, next] = soundingAt(writes);
    assertPitch(first.hz, hzOf(60 + semitones));
    assertPitch(other.hz, hzOf(60));
    assertPitch(next.hz, hzOf(72 + semitones));
  }
});

test('resetting the controllers takes the bend off', () => {
  const [voice] = soundingAt(midiSynth([bend(0, 8191), on(1 * MS, 60), control(2 * MS, RESET_CONTROLLERS, 0)]).writes);
  assertPitch(voice.hz, hzOf(60));
});

test('unplugging the controller releases the notes and takes the bend off on every channel', () => {
  for (const channel of [1, 16]) {
    const { writes } = midiSynth([bend(0, 8191, channel), on(1 * MS, 60, 127, channel), unplug(2 * MS), on(4 * MS, 64, 127, channel)]);
    assert.deepEqual(notesAt(writes, 3 * MS), []);
    const [voice] = soundingAt(writes);
    assertPitch(voice.hz, hzOf(64));
  }
});

test('the level goes with the square of the velocity and of the channel volume', () => {
  const softer = (velocity, volume) => soundingAt(midiSynth([control(0, VOLUME, volume), on(1 * MS, 60, velocity)]).writes)[0].softer;
  assert.equal(softer(127, 127), 0);
  assert.equal(softer(64, 127), Math.round(40 * Math.log10(127 / 64) / 0.75));
  assert.equal(softer(127, 64), softer(64, 127));
  assert.equal(softer(64, 64), 2 * softer(64, 127));
  assert.equal(softer(127, 0), SILENT);
  assert.equal(softer(1, 1), SILENT);
});

test('a volume change is heard in notes that are sounding', () => {
  const { writes } = midiSynth([on(0, 60), on(0, 62, 127, 2), control(10 * MS, VOLUME, 0)]);
  assert.deepEqual(soundingAt(writes).map(({ softer }) => softer), [SILENT, 0]);
});

test('where both operators are heard, as in the organ, both get softer', () => {
  const organ = (velocity) => soundingAt(midiSynth([program(0, ORGAN), on(1 * MS, 60, velocity)]).writes)[0];
  const piano = (velocity) => soundingAt(midiSynth([on(1 * MS, 60, velocity)]).writes)[0];
  assert.equal(organ(64).modulator - organ(127).modulator, organ(64).softer - organ(127).softer);
  assert.equal(piano(64).modulator, piano(127).modulator);
});

test('a sound brings its own waveform and its own way to join the operators', () => {
  const { writes } = midiSynth([program(0, ORGAN), on(0, 60), program(1 * MS, ETHNIC), on(1 * MS, 62)]);
  assert.deepEqual(soundingAt(writes).map(({ additive, wave }) => ({ additive, wave })), [{ additive: true, wave: 0 }, { additive: false, wave: 1 }]);
  assert.deepEqual(writes[0], { us: 0, register: 0x01, value: 0x20 });   // the chip ignores waveforms without it
});

test('each of the sixteen families of programs has its own sound, audible on every key from C2 to C7', () => {
  const heard = Array.from({ length: 16 }, (_, family) => {
    for (const note of [36, 60, 96]) {
      const { pcm } = midiSynth([program(0, family * 8 + 7), on(0, note), off(600 * MS, note)]);
      assert.ok(loudest(pcm, 0, 600 * MS) > 500, `family ${family}, note ${note}: ${loudest(pcm, 0, 600 * MS)}`);
    }
    return Buffer.from(midiSynth([program(0, family * 8), on(0, 60), off(300 * MS, 60)]).pcm.buffer).toString('base64');
  });
  assert.equal(new Set(heard).size, 16);
});

test('a program change leaves the notes that are sounding alone', () => {
  const { writes } = midiSynth([on(0, 60), program(10 * MS, ORGAN)]);
  assert.ok(writes.every(({ us }) => us === 0));
});

test('channel 10 plays drums, which die away by themselves', () => {
  for (const note of DRUMS) {
    const { pcm } = midiSynth([on(0, note, 127, PERCUSSION), off(3 * SECOND, note, PERCUSSION)]);
    assert.ok(loudest(pcm, 0, 100 * MS) > 400, `drum ${note} starts at ${loudest(pcm, 0, 100 * MS)}`);
    assert.ok(loudest(pcm, 2.5 * SECOND, 2.9 * SECOND) < 40, `drum ${note} ends at ${loudest(pcm, 2.5 * SECOND, 2.9 * SECOND)}`);
  }
});

test('letting go of a drum does not cut it off', () => {
  const ring = (offAt) => midiSynth([on(0, CRASH, 127, PERCUSSION), off(offAt, CRASH, PERCUSSION), off(SECOND, 0)]).pcm;
  const [tapped, held] = [ring(5 * MS), ring(900 * MS)].map((pcm) => loudest(pcm, 300 * MS, 400 * MS));
  assert.ok(tapped > held * 0.7, `${tapped} after a tap, ${held} held`);
});

test('a drum number with no drum is silent, and a drum ignores the program', () => {
  const silent = Array.from({ length: 128 }, (_, note) => note).filter((note) => !DRUMS.includes(note));
  assert.deepEqual(soundingAt(midiSynth(silent.map((note) => on(0, note, 127, PERCUSSION))).writes), []);
  const snare = (...first) => midiSynth([...first, on(MS, SNARE, 127, PERCUSSION)]).writes;
  assert.deepEqual(snare(program(0, ORGAN, PERCUSSION)), snare());
});
