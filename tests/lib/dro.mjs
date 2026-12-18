// SPDX-License-Identifier: MIT
// DOSBox raw OPL captures, format 2.0.

const SIGNATURE = 'DBRAWOPL';
const HEADER_BYTES = 26;
const SECOND_CHIP = 0x80;

export function parseDro(file) {
  if (file.toString('latin1', 0, 8) !== SIGNATURE || file.readUInt16LE(8) !== 2) {
    throw new Error('not a DRO 2.0 file');
  }
  const pairs = file.readUInt32LE(12);
  const [shortDelay, longDelay, codemapLength] = file.subarray(23, HEADER_BYTES);
  const codemap = file.subarray(HEADER_BYTES, HEADER_BYTES + codemapLength);
  const data = file.subarray(HEADER_BYTES + codemapLength);

  const writes = [];
  let ms = 0;
  for (let i = 0; i < pairs; i++) {
    const [code, value] = data.subarray(i * 2, i * 2 + 2);
    if (code === shortDelay) ms += value + 1;
    else if (code === longDelay) ms += (value + 1) * 256;
    else if (code & SECOND_CHIP) throw new Error('the Sound Expander has one chip');
    else writes.push({ ms, register: codemap[code], value });
  }
  return { writes, ms };
}

export function encodeDro(writes, endMs) {
  const codemap = [...new Set(writes.map((w) => w.register))];
  const [shortDelay, longDelay] = [codemap.length, codemap.length + 1];
  const pairs = [];
  let now = 0;
  const delayTo = (ms) => {
    for (; ms - now >= 256; now += 256) pairs.push(longDelay, 0);
    if (ms > now) pairs.push(shortDelay, ms - now - 1);
    now = ms;
  };
  for (const { ms, register, value } of writes) {
    delayTo(ms);
    pairs.push(codemap.indexOf(register), value);
  }
  delayTo(endMs);

  const header = Buffer.alloc(HEADER_BYTES);
  header.write(SIGNATURE, 0, 'latin1');
  header.writeUInt16LE(2, 8);
  header.writeUInt32LE(pairs.length / 2, 12);
  header.writeUInt32LE(endMs, 16);
  header.set([shortDelay, longDelay, codemap.length], 23);
  return Buffer.concat([header, Buffer.from(codemap), Buffer.from(pairs)]);
}
