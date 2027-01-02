// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';

import { CPU_HZ, keyboard } from './lib/bench.mjs';

const NOTE_OFF = 0x80, NOTE_ON = 0x90, CONTROL = 0xB0;
const SUSTAIN = 64, ALL_SOUND_OFF = 120, RESET_CONTROLLERS = 121, ALL_NOTES_OFF = 123, POLY_MODE = 127;
const LOW_C = 36, HIGH_C = 96, PERCUSSION = 10;
const MS = 1000;
const SLOWEST_SCAN = 55 * MS, SCAN_120_BPM = 20 * MS;
const SCAN_LASTS = 8 * 33 * 10;

const on = (us, note, channel = 1, velocity = 100) => ({ us, midi: [NOTE_ON, channel, note, velocity] });
const off = (us, note, channel = 1) => ({ us, midi: [NOTE_OFF, channel, note, 0] });
const control = (us, number, value, channel = 1) => ({ us, midi: [CONTROL, channel, number, value] });
const scans = (count, every = SCAN_120_BPM) => Array.from({ length: count }, (_, n) => ({ us: (n + 1) * every, scan: true }));
const at = (scan, every = SCAN_120_BPM) => scan * every + SCAN_LASTS + MS;   // after that scan, before the next

// 'd' and 'u' for the key down and up at each scan.
const keyAt = (found, note) => found.map((keys) => keys.includes(note - LOW_C) ? 'd' : 'u').join('');

test('the 61 keys are MIDI\'s notes 36 to 96, and no other note is a key', () => {
  const script = [], notes = Array.from({ length: 128 }, (_, note) => note);
  for (const note of notes) script.push(on(at(2 * note), note), off(at(2 * note + 1), note));
  const found = keyboard([...script, ...scans(257)]);
  for (const note of notes) {
    const expected = note >= LOW_C && note <= HIGH_C ? [note - LOW_C] : [];
    assert.deepEqual(found[2 * note], expected, `note ${note}`);
    assert.deepEqual(found[2 * note + 1], [], `after note ${note}`);
  }
});

test('a chord is down at once, in one row of keys or in several', () => {
  const chord = [36, 40, 43, 60, 96];
  const found = keyboard([...chord.map((note) => on(at(1), note)), ...scans(2)]);
  assert.deepEqual(found[1], chord.map((note) => note - LOW_C));
});

for (const every of [SLOWEST_SCAN, SCAN_120_BPM]) {
  test(`a note shorter than the ${every / MS} ms between scans is still heard, once`, () => {
    const found = keyboard([on(at(1, every), 60), off(at(1, every) + 2 * MS, 60), ...scans(5, every)]);
    assert.equal(keyAt(found, 60), 'uduuu');
  });

  test(`a key released and struck again between two scans ${every / MS} ms apart goes up first`, () => {
    const again = at(2, every);
    const found = keyboard([on(at(1, every), 60), off(again, 60), on(again + 2 * MS, 60), ...scans(6, every)]);
    assert.equal(keyAt(found, 60), 'ududdd');
  });

  test(`two short notes between two scans ${every / MS} ms apart are both heard`, () => {
    const first = at(1, every);
    const found = keyboard([on(first, 60), off(first + 2 * MS, 60), on(first + 4 * MS, 60), off(first + 6 * MS, 60), ...scans(6, every)]);
    assert.equal(keyAt(found, 60), 'ududuu');
  });
}

for (const held of [2, 7]) {
  test(`a release after ${held} scans and a new strike are heard wherever in a scan they fall`, () => {
    for (let offset = 0; offset < SCAN_LASTS + 200; offset += 70) {
      const released = (1 + held) * SCAN_120_BPM + offset;
      const found = keyboard([on(at(1), 60), off(released, 60), on(released + 5 * MS, 60), ...scans(held + 5)]);
      assert.match(keyAt(found, 60), /^ud+ud+$/, `released ${offset} us into a scan`);
    }
  });
}

test('reading the chip\'s status does not count as a scan', () => {
  const found = keyboard([on(at(1), LOW_C), { us: at(1) + MS, readStatus: true }, off(at(1) + 2 * MS, LOW_C), ...scans(4)]);
  assert.equal(keyAt(found, LOW_C), 'uduu');
});

test('a program that reads one row without a pause sees its keys go down and up', () => {
  const reads = Array.from({ length: 40000 }, (_, n) => ({ us: 10 * (n + 1), readRow: 3 }));
  const found = keyboard([on(50 * MS, 60), off(200 * MS, 60), ...reads]);
  const key = 60 - LOW_C;
  assert.deepEqual(found[18000], [key]);
  assert.deepEqual(found.at(-1), []);
});

test('a program that reads one row for longer than the cycle counter takes to wrap still sees a key at once', () => {
  const every = 50, wrapsAt = 2 ** 32 / (CPU_HZ / 1e6), struck = Math.ceil(wrapsAt / every) * every + 10 * MS;
  const reads = Array.from({ length: (struck + 10 * MS) / every }, (_, n) => ({ us: every * (n + 1), readRow: 3 }));
  assert.deepEqual(keyboard([on(struck, 60), ...reads]).at(-1), [60 - LOW_C]);
});

test('a new strike is heard when the software scans again after seconds of silence', () => {
  for (const pause of [2, 3, 4, 5, 6]) {
    const resumed = pause * 1000 * MS, released = resumed + 1500;   // while that scan reads the note's row
    const later = Array.from({ length: 6 }, (_, n) => ({ us: resumed + n * SCAN_120_BPM, scan: true }));
    const found = keyboard([...scans(3), on(at(1), 60), off(released, 60), on(released + 5 * MS, 60), ...later]);
    assert.match(keyAt(found, 60), /^ud+ud+$/, `after ${pause} s`);
  }
});

test('a note-on at velocity 0 is a release', () => {
  const found = keyboard([on(at(1), 60), on(at(2), 60, 1, 0), ...scans(3)]);
  assert.equal(keyAt(found, 60), 'udu');
});

test('a key that two channels hold stays down until both let go', () => {
  const found = keyboard([on(at(1), 60, 1), on(at(1), 60, 2), off(at(3), 60, 1), off(at(4), 60, 2), ...scans(6)]);
  assert.equal(keyAt(found, 60).slice(-3), 'duu');
});

test('the percussion channel presses nothing', () => {
  assert.deepEqual(keyboard([on(at(1), 60, PERCUSSION), ...scans(2)])[1], []);
});

test('the sustain pedal holds the released keys of its channel', () => {
  const found = keyboard([
    control(at(1), SUSTAIN, 127), on(at(1), 60), on(at(1), 64, 2),
    off(at(2), 60), off(at(2), 64, 2),
    control(at(4), SUSTAIN, 0), ...scans(6),
  ]);
  assert.equal(keyAt(found, 60), 'uddduu');
  assert.equal(keyAt(found, 64), 'uduuuu');
});

test('a pedal value of 64 is down and 63 is up', () => {
  for (const [value, expected] of [[64, [60 - LOW_C]], [63, []]]) {
    assert.deepEqual(keyboard([control(at(1), SUSTAIN, value), on(at(1), 60), off(at(2), 60), ...scans(4)]).at(-1), expected);
  }
});

test('lifting the pedal leaves a key down that is still held', () => {
  const found = keyboard([
    control(at(1), SUSTAIN, 127), on(at(1), 60), off(at(2), 60), on(at(3), 60), control(at(6), SUSTAIN, 0), ...scans(8),
  ]);
  assert.equal(keyAt(found, 60), 'uddudddd');
});

for (const [name, number] of [['all sound off', ALL_SOUND_OFF], ['all notes off', ALL_NOTES_OFF], ['a change of mode', POLY_MODE]]) {
  test(`${name} releases its channel, pedal and all`, () => {
    const found = keyboard([
      control(at(1), SUSTAIN, 127), on(at(1), 60), off(at(2), 60), on(at(1), 62), on(at(1), 64, 2),
      control(at(3), number, 0), ...scans(5),
    ]);
    assert.deepEqual(found.at(-1), [64 - LOW_C]);
  });
}

test('resetting the controllers lifts the pedal and keeps the held keys', () => {
  const found = keyboard([
    control(at(1), SUSTAIN, 127), on(at(1), 60), off(at(2), 60), on(at(1), 62), control(at(3), RESET_CONTROLLERS, 0), ...scans(5),
  ]);
  assert.deepEqual(found.at(-1), [62 - LOW_C]);
});

test('unplugging the controller releases every key', () => {
  const found = keyboard([on(at(1), 60), on(at(1), 64, 16), { us: at(2), unplug: true }, ...scans(4)]);
  assert.deepEqual(found.at(-1), []);
});

test('keys played before the software runs are not played back when it starts', () => {
  const start = 1000 * MS;
  const found = keyboard([on(500 * MS, 60), off(510 * MS, 60), { us: start, scan: true }, { us: start + SCAN_120_BPM, scan: true }]);
  assert.deepEqual(found, [[], []]);
});

test('the cycle counter may wrap anywhere', () => {
  const script = [on(at(1), 60), off(at(1) + 2 * MS, 60), on(at(1) + 4 * MS, 60), off(at(5), 60), ...scans(8)];
  const expected = keyboard(script);
  for (const us of [at(1), at(1) + 3 * MS, 2 * SCAN_120_BPM + 1500, at(3)]) {
    assert.deepEqual(keyboard(script, { firstStamp: 2 ** 32 - us * (CPU_HZ / 1e6) }), expected, `at ${us} us`);
  }
});
