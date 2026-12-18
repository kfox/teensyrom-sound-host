// SPDX-License-Identifier: MIT
// Writes the DRO traces beside this file:  node tests/fixtures/make-traces.mjs
import fs from 'node:fs';
import path from 'node:path';
import { encodeDro } from '../lib/dro.mjs';

const MODULATOR_OF = [0, 1, 2, 8, 9, 10, 16, 17, 18];
const CARRIER_OFFSET = 3;
const KEY_ON = 0x20;
const OCTAVE = 4 << 2;
const SCALE = [0x157, 0x181, 0x1B0, 0x1CA, 0x202, 0x241, 0x287, 0x2AE, 0x303];

const voice = (ms, channel, feedback) => {
  const op = MODULATOR_OF[channel];
  const patch = [[0x20, 0x21, 0x22], [0x40, 0x1A, 0x00], [0x60, 0xF3, 0xF4], [0x80, 0x25, 0x27]];
  return [
    ...patch.flatMap(([base, modulator, carrier]) => [
      { ms, register: base + op, value: modulator },
      { ms, register: base + op + CARRIER_OFFSET, value: carrier },
    ]),
    { ms, register: 0xC0 + channel, value: feedback << 1 },
  ];
};

const note = (ms, channel, fnum, on) => [
  { ms, register: 0xA0 + channel, value: fnum & 0xFF },
  { ms, register: 0xB0 + channel, value: (on ? KEY_ON : 0) | OCTAVE | (fnum >> 8) },
];

const melody = [
  ...SCALE.flatMap((_, channel) => voice(0, channel, channel % 8)),
  ...SCALE.flatMap((fnum, channel) => note(5 + channel * 40, channel, fnum, true)),
  ...SCALE.flatMap((fnum, channel) => note(400 + channel * 3, channel, fnum, false)),
];

const RHYTHM = 0xBD;
const DRUMS = [0x10, 0x08, 0x04, 0x02, 0x01];
const rhythm = [
  ...[6, 7, 8].flatMap((channel) => [...voice(0, channel, 3), ...note(0, channel, SCALE[channel], false)]),
  ...DRUMS.flatMap((drum, beat) => [
    { ms: 5 + beat * 60, register: RHYTHM, value: 0xE0 | drum },
    { ms: 45 + beat * 60, register: RHYTHM, value: 0xE0 },
  ]),
];

const save = (name, writes, endMs) => fs.writeFileSync(path.join(import.meta.dirname, name), encodeDro(writes, endMs));
save('melody.dro', melody, 700);
save('rhythm.dro', rhythm, 400);
