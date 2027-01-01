// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

import { BUS_HZ, CPU_HZ, OPL_HZ, direct, end, onBus, read, write } from './lib/bench.mjs';
import { parseDro } from './lib/dro.mjs';

const SELECT = 0x40, DATA = 0x50, STATUS = 0x60;
const IDLE = '06', TIMER1 = 'C6', TIMER2 = 'A6', BOTH = 'E6';
const RESET_FLAGS = 0x80, MASK_1 = 0x40, MASK_2 = 0x20, START_1 = 0x01, START_2 = 0x02;
const LDA_STA_CYCLES = 6;

const setRegister = (cycle, register, value) => [
  write(cycle, SELECT, register),
  write(cycle + LDA_STA_CYCLES, DATA, value),
];
const cyclesIn = (masterClocks) => Math.ceil(masterClocks * BUS_HZ / OPL_HZ);
const TICK_1 = 288, TICK_2 = 1152;

const statusesAt = (setup, cycles, options) =>
  onBus([...setup, ...cycles.map((c) => read(c, STATUS))], options).reads;

test('only the Sound Expander\'s ports answer, mirrored every 128 bytes', () => {
  const addresses = Array.from({ length: 256 }, (_, address) => address);
  const { reads } = onBus(addresses.map((address) => read(address, address)));
  for (const address of addresses) {
    const port = address & 0x7F;
    const expected = port === STATUS ? IDLE : port >= 0x08 && port <= 0x0F ? 'FF' : '--';
    assert.equal(reads[address], expected, `$DF${address.toString(16)}`);
  }
});

test('only $DF40 and $DF50 and their mirrors take writes', () => {
  const startsTimer = (select, data) => onBus([
    write(0, select, 0x02), write(6, data, 0xFF),
    write(12, select, 0x04), write(18, data, START_1),
    read(1000, STATUS),
  ]).reads[0] === TIMER1;
  for (let address = 0; address < 256; address++) {
    const port = address & 0x7F;
    assert.equal(startsTimer(address, DATA), port === SELECT, `select through $DF${address.toString(16)}`);
    assert.equal(startsTimer(SELECT, address), port === DATA, `data through $DF${address.toString(16)}`);
  }
});

test('the AdLib timer probe finds the chip', () => {
  const probe = [
    ...setRegister(0, 0x04, MASK_1 | MASK_2),
    ...setRegister(20, 0x04, RESET_FLAGS),
    read(40, STATUS),
    ...setRegister(50, 0x02, 0xFF),
    ...setRegister(70, 0x04, MASK_2 | START_1),
    read(200, STATUS),
    ...setRegister(210, 0x04, MASK_1 | MASK_2),
    ...setRegister(230, 0x04, RESET_FLAGS),
    read(250, STATUS),
  ];
  assert.deepEqual(onBus(probe).reads, [IDLE, TIMER1, IDLE]);
});

for (const [name, register, start, tick, flag] of [['1', 0x02, START_1, TICK_1, TIMER1], ['2', 0x03, START_2, TICK_2, TIMER2]]) {
  test(`timer ${name} overflows after 256 - preset ticks`, () => {
    for (const preset of [0x00, 0x80, 0xFF]) {
      const started = 20 + LDA_STA_CYCLES;
      const due = started + cyclesIn((256 - preset) * tick);
      const setup = [...setRegister(0, register, preset), ...setRegister(20, 0x04, start)];
      assert.deepEqual(statusesAt(setup, [due - 2, due + 2]), [IDLE, flag], `preset ${preset}`);
    }
  });
}

test('a flag stays up until it is reset, and the timer runs on', () => {
  const period = cyclesIn(TICK_1);
  const started = 26;
  const script = [
    ...setRegister(0, 0x02, 0xFF),
    ...setRegister(20, 0x04, START_1),
    read(started + period * 5 + 10, STATUS),
    ...setRegister(started + period * 5 + 12, 0x04, RESET_FLAGS),
    read(started + period * 5 + 30, STATUS),
    read(started + period * 6 + 10, STATUS),
  ];
  assert.deepEqual(onBus(script).reads, [TIMER1, IDLE, TIMER1]);
});

test('a thousand overflows later the timer has not drifted', () => {
  const due = 26 + cyclesIn(1000 * TICK_1);
  const setup = [
    ...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x04, START_1),
    ...setRegister(due - 40, 0x04, RESET_FLAGS),
  ];
  assert.deepEqual(statusesAt(setup, [due - 2, due + 2]), [IDLE, TIMER1]);
});

test('a control write that keeps a timer running restarts it, as in VICE', () => {
  const restarted = 66;
  const due = restarted + cyclesIn(TICK_1);
  const setup = [...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x04, START_1), ...setRegister(60, 0x04, START_1)];
  assert.deepEqual(statusesAt(setup, [due - 2, due + 2]), [IDLE, TIMER1]);
});

test('the selected register stays selected from one data write to the next', () => {
  const setup = [
    ...setRegister(0, 0x02, 0x00), write(10, DATA, 0xFF),
    ...setRegister(20, 0x04, START_1),
  ];
  assert.deepEqual(statusesAt(setup, [200]), [TIMER1]);
});

test('a reset in the very cycle of an overflow does not hold the next one back', () => {
  const started = 46;
  for (let reset = started + 78; reset < started + 90; reset++) {
    const script = [
      ...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x03, 0x00),
      ...setRegister(40, 0x04, START_1 | START_2),
      write(reset - LDA_STA_CYCLES, SELECT, 0x04), write(reset, DATA, RESET_FLAGS),
      read(reset + cyclesIn(TICK_1) + 2, STATUS),
    ];
    assert.deepEqual(onBus(script).reads, [TIMER1], `reset at cycle ${reset}`);
  }
});

test('a masked flag reads as down, and masking clears it', () => {
  const script = [
    ...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x03, 0xFF),
    ...setRegister(40, 0x04, START_1 | START_2),
    read(500, STATUS),
    ...setRegister(510, 0x04, MASK_1),
    read(530, STATUS),
    ...setRegister(540, 0x04, 0x00),
    read(560, STATUS),
  ];
  assert.deepEqual(onBus(script).reads, [BOTH, TIMER2, TIMER2]);
});

test('an overflow under a mask stays hidden until the mask is lifted', () => {
  const script = [
    ...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x04, START_1),
    ...setRegister(30, 0x04, MASK_1 | START_1),
    read(500, STATUS),
    ...setRegister(510, 0x04, 0x00),
    read(520, STATUS),
  ];
  assert.deepEqual(onBus(script).reads, [IDLE, TIMER1]);
});

test('a stopped timer raises nothing', () => {
  const setup = [...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x04, START_1), ...setRegister(40, 0x04, 0)];
  assert.deepEqual(statusesAt(setup, [5000]), [IDLE]);
});

test('the cycle counter wrapping moves neither the timers nor the sound', () => {
  const script = [...scriptOf(trace('melody.dro')), read(1_000_000, STATUS)];
  const beforeWrap = { 'first-stamp': 2 ** 32 - CPU_HZ / 10 };
  const [plain, wrapped] = [onBus(script), onBus(script, beforeWrap)];
  assert.deepEqual(wrapped.pcm, plain.pcm);

  const setup = [...setRegister(0, 0x02, 0x00), ...setRegister(20, 0x04, START_1)];
  const due = 26 + cyclesIn(256 * TICK_1);
  assert.deepEqual(statusesAt(setup, [due - 2, due + 2], { 'first-stamp': 2 ** 32 - CPU_HZ / 1000 }), [IDLE, TIMER1]);
});

test('a timer flag outlives a wrap of the cycle counter', () => {
  const wrapCycles = Math.ceil(2 ** 32 / CPU_HZ * BUS_HZ);
  const setup = [...setRegister(0, 0x02, 0xFF), ...setRegister(20, 0x04, START_1)];
  const polls = [0.25, 0.5, 0.75, 1, 1.25].map((share) => Math.round(wrapCycles * share));
  assert.deepEqual(statusesAt(setup, polls), polls.map(() => TIMER1));
});

// INC $DF50 writes the data port twice in six cycles, as fast as a 6502 can.
const incData = (count) => Array.from({ length: count }, (_, i) => [write(i * 6, DATA, 0), write(i * 6 + 1, DATA, 1)]).flat();
const C128_HZ = 2 * BUS_HZ;
const HALF_MS = Math.round(C128_HZ / 2000);

test('a C128 writing at 2 MHz never fills the queue', () => {
  const script = [write(0, SELECT, 0xA0), ...incData(20_000)];
  const { high, dropped } = onBus(script, { 'bus-hz': C128_HZ, 'render-every': HALF_MS });
  assert.equal(dropped, 0);
  assert.ok(high > 500 && high < 2048, `high-water mark ${high}`);
});

test('writes past a full queue are counted', () => {
  const { high, dropped } = onBus(incData(1500), { 'render-every': 1_000_000 });
  assert.deepEqual({ high, dropped }, { high: 2048, dropped: 3000 - 2048 });
});

const trace = (name) => parseDro(fs.readFileSync(path.join(import.meta.dirname, 'fixtures', name)));

// The writes as a 6502 player issues them, one after another from each tick.
const WRITE_PAIR_CYCLES = 30;
function timedWrites({ writes }) {
  let free = 0;
  return writes.map(({ ms, register, value }) => {
    const cycle = Math.max(free, Math.round(ms * BUS_HZ / 1000));
    free = cycle + WRITE_PAIR_CYCLES;
    return { cycle, register, value };
  });
}

const scriptOf = (dro) => [
  ...timedWrites(dro).flatMap(({ cycle, register, value }) => setRegister(cycle, register, value)),
  end(Math.round(dro.ms * BUS_HZ / 1000)),
];

// The first sample at or after the bus cycle in which the data port was written.
function sampleOf(cycle) {
  const stamp = BigInt(cycle) * BigInt(CPU_HZ) / BigInt(BUS_HZ);
  const samplesTimesPeriod = stamp * BigInt(OPL_HZ);
  const period = 72n * BigInt(CPU_HZ);
  return Number((samplesTimesPeriod + period - 1n) / period);
}

const sha256 = (samples) => crypto.createHash('sha256').update(Buffer.from(samples.buffer, samples.byteOffset, samples.byteLength)).digest('hex');
const peakOf = (samples) => samples.reduce((peak, s) => Math.max(peak, Math.abs(s)), 0);

const GOLDEN = {
  'melody.dro': 'dab572d66b7c02559acfdfd4e031a8f766e7b0b9eccaff6159d04a0027b8b74a',
  'rhythm.dro': 'f6c939825d4f71e1621658df9414d440efc74478d4ab37ef843726a14da8f84b',
};

for (const [name, golden] of Object.entries(GOLDEN)) {
  test(`${name} plays each write at its own sample, and as it always has`, () => {
    const dro = trace(name);
    const { pcm, dropped } = onBus(scriptOf(dro));
    const atSamples = timedWrites(dro).map((w) => ({ ...w, sample: sampleOf(w.cycle + LDA_STA_CYCLES) }));

    assert.equal(dropped, 0);
    assert.ok(peakOf(pcm) > 1000, `peak ${peakOf(pcm)}`);
    assert.deepEqual(pcm, direct(atSamples, pcm.length));
    assert.equal(sha256(pcm), golden);
  });

  test(`${name} sounds the same however late the renderer runs`, () => {
    const script = scriptOf(trace(name));
    const late = onBus(script, { 'render-every': 3000 }).pcm;
    assert.deepEqual(late, onBus(script).pcm.subarray(0, late.length));
  });
}

const WAVEFORM_ENABLE = 0x20, HALF_SINE = 1;
const halfSines = (enable) => [
  { register: 0x01, value: enable },
  ...Array.from({ length: 0x16 }, (_, i) => ({ register: 0xE0 + i, value: HALF_SINE })),
].map((write, i) => ({ cycle: i * WRITE_PAIR_CYCLES, ...write }));

const START = 1000;
const melodyAfter = (setup) => [
  ...setup,
  ...timedWrites(trace('melody.dro')).map((w) => ({ ...w, cycle: START + w.cycle })),
];
const play = (writes, model) => onBus([
  ...writes.flatMap(({ cycle, register, value }) => setRegister(cycle, register, value)),
  end(START + Math.round(BUS_HZ / 5)),
], { model }).pcm;

test('the YM3812 waveforms do nothing on a YM3526', () => {
  assert.deepEqual(play(melodyAfter(halfSines(WAVEFORM_ENABLE)), 'YM3526'), play(melodyAfter([]), 'YM3526'));
});

test('the YM3812 plays its own waveforms, once they are enabled', () => {
  const writes = melodyAfter(halfSines(WAVEFORM_ENABLE));
  const pcm = play(writes, 'YM3812');
  const atSamples = writes.map((w) => ({ ...w, sample: sampleOf(w.cycle + LDA_STA_CYCLES) }));
  const sines = play(melodyAfter([]), 'YM3812');

  assert.deepEqual(pcm, direct(atSamples, pcm.length, 'YM3812'));
  assert.notDeepEqual(pcm, sines);
  assert.deepEqual(play(melodyAfter(halfSines(0)), 'YM3812'), sines);
});
