// SPDX-License-Identifier: MIT
// Builds the native programs the tests drive, once per test process.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';

const TESTS = path.join(import.meta.dirname, '..');
const HOST = path.join(TESTS, '..', 'SoundHost');
const WARNINGS = ['-Wall', '-Wextra', '-Werror'];

export const BUS_HZ = 1022727;
export const OPL_HZ = 3579545;
export const CPU_HZ = 816000000;

export const workDir = fs.mkdtempSync(path.join(os.tmpdir(), 'sound-host-'));
process.on('exit', () => fs.rmSync(workDir, { recursive: true, force: true }));

function run(exe, args, input) {
  const ran = spawnSync(exe, args, { encoding: 'utf8', input, maxBuffer: Infinity });
  assert.equal(ran.status, 0, `${exe} ${args.join(' ')}\n${ran.error ?? ''}${ran.stderr}`);
  return ran.stdout;
}

function build() {
  const at = (name) => path.join(workDir, name);
  for (const core of ['emu8950', 'emuadpcm']) {
    run('cc', ['-std=gnu11', '-O2', '-ffp-contract=off', '-c', '-o', at(`${core}.o`), path.join(HOST, `${core}.c`)]);
  }
  const chip = [at('emu8950.o'), at('emuadpcm.o')];
  run('c++', ['-std=gnu++17', '-O2', ...WARNINGS, '-I', HOST, '-o', at('harness'), path.join(TESTS, 'device_harness.cpp'), ...chip]);
  run('cc', ['-std=gnu11', '-O2', ...WARNINGS, '-I', HOST, '-o', at('reference'), path.join(TESTS, 'reference_render.c'), ...chip, '-lm']);
  run('c++', ['-std=gnu++17', '-O2', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('audio'), path.join(TESTS, 'audio_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-I', path.join(TESTS, 'stubs'), '-o', at('usb'), path.join(TESTS, 'usb_harness.cpp'), path.join(HOST, 'UsbAudioOut.cpp')]);
  const resid = fs.readdirSync(HOST).filter((name) => /^(envelope|extfilt|filter|pot|sid|voice|wave.*)\.cpp$/.test(name));
  run('c++', ['-std=gnu++17', '-O2', '-ffp-contract=off', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', HOST,
    '-o', at('sid'), path.join(TESTS, 'sid_harness.cpp'), ...resid.map((name) => path.join(HOST, name))]);
  run('c++', ['-std=gnu++17', '-O2', '-ffp-contract=off', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('voice'), path.join(TESTS, 'voice_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-ffp-contract=off', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('speech64'), path.join(TESTS, 'speech64_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-ffp-contract=off', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('hearsay'), path.join(TESTS, 'hearsay_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-ffp-contract=off', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('digimax'), path.join(TESTS, 'digimax_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('keyboard'), path.join(TESTS, 'keyboard_harness.cpp')]);
  run('c++', ['-std=gnu++17', '-O2', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', ...WARNINGS, '-I', HOST,
    '-o', at('synth'), path.join(TESTS, 'synth_harness.cpp'), ...chip]);
  return { synth: at('synth'), keyboard: at('keyboard'), digimax: at('digimax'), hearsay: at('hearsay'), speech64: at('speech64'), voice: at('voice'), sid: at('sid'), harness: at('harness'), reference: at('reference'), audio: at('audio'), usb: at('usb') };
}
const built = build();

const samplesOf = (file) => {
  const bytes = fs.readFileSync(file);
  return new Int16Array(bytes.buffer, bytes.byteOffset, bytes.length / 2);
};

export const write = (cycle, address, value) => `w ${cycle} ${address} ${value}`;
export const read = (cycle, address) => `r ${cycle} ${address}`;
export const end = (cycle) => `e ${cycle}`;

// { reads, high, dropped, pcm } after the script ran on the simulated bus.
export function onBus(script, options = {}) {
  const pcm = path.join(workDir, 'bus.pcm');
  const args = Object.entries({ ...options, pcm }).flatMap(([name, value]) => [`--${name}`, String(value)]);
  const lines = run(built.harness, args, `${script.join('\n')}\n`).trim().split('\n');
  const [, high, dropped] = /^queue high (\d+) dropped (\d+)$/.exec(lines.pop());
  return { reads: lines, high: Number(high), dropped: Number(dropped), pcm: samplesOf(pcm) };
}

// The samples emu8950 gives when each { sample, register, value } is written right at its sample.
export function direct(writes, samples, model = 'YM3526') {
  const pcm = path.join(workDir, 'reference.pcm');
  const script = writes.map((w) => `${w.sample} ${w.register} ${w.value}`).join('\n');
  run(built.reference, [String(samples), pcm, model], `${script}\n`);
  return samplesOf(pcm);
}

// 16-bit samples at the chip's rate, converted to 48 kHz.
export function resample(samples) {
  const [from, to] = ['chip.pcm', 'usb.pcm'].map((name) => path.join(workDir, name));
  fs.writeFileSync(from, samples);
  run(built.audio, ['resample', from, to]);
  return samplesOf(to);
}

export const ringText = (script) => run(built.audio, ['ring'], `${script.join('\n')}\n`).trimEnd().split('\n');
export const onRing = (script) => ringText(script).map((line) => line.split(' ').map(Number));

const hex = (bytes) => `${bytes.map((byte) => byte.toString(16)).join(' ')}\n`;

export const describeAudio = (bytes) => run(built.audio, ['describe'], hex(bytes)).trim();

// The requests that devices plugged in one after another get, and the starts and stops of their streams.
export const plugIn = (devices, { loudest = 0, refused = [], unplugAfter = 0 } = {}) =>
  run(built.usb, [String(loudest), refused.join(), String(unplugAfter)], devices.map(hex).join('')).trim().split('\n');

// { answers, pcm }: what the Magic Voice answered to the script, and its 48 kHz samples.
export function magicVoice(script, { renderEvery = 1, firstStamp = 0 } = {}) {
  const pcm = path.join(workDir, 'voice.pcm');
  const cycle = (line) => Number(line.split(' ')[1]);
  const inOrder = [...script].sort((a, b) => cycle(a) - cycle(b));
  const answers = run(built.voice, [renderEvery, firstStamp, pcm].map(String), `${inOrder.join('\n')}\n`).trim();
  return { answers: answers ? answers.split('\n') : [], pcm: samplesOf(pcm) };
}

// { answers, pcm }: what the Speech 64 answered to the script with these 2048 bytes in its chip, and its 48 kHz samples.
export function speech64(chipRom, script, { busHz = BUS_HZ, renderEvery = 1, firstStamp = 0 } = {}) {
  const [rom, pcm] = ['chip.rom', 'speech64.pcm'].map((name) => path.join(workDir, name));
  fs.writeFileSync(rom, chipRom);
  const answers = run(built.speech64, ['play', rom, busHz, renderEvery, firstStamp, pcm].map(String), `${script.join('\n')}\n`).trim();
  return { answers: answers ? answers.split('\n') : [], pcm: samplesOf(pcm) };
}

// The samples that the SP0256 itself makes of allophone 0, with these 2048 bytes in it.
export function spokenByChip(chipRom) {
  const [rom, pcm] = ['chip.rom', 'chip.pcm'].map((name) => path.join(workDir, name));
  fs.writeFileSync(rom, chipRom);
  run(built.speech64, ['chip', rom, pcm]);
  return samplesOf(pcm);
}

// Whether the host takes the contents of an .s64 file, and what it makes of them.
export function prepareS64(contents) {
  const [from, to] = ['from.s64', 'to.s64'].map((name) => path.join(workDir, name));
  fs.writeFileSync(from, contents);
  const answer = run(built.speech64, ['prepare', from, to]).trim();
  return { taken: answer === 'taken', prepared: fs.readFileSync(to) };
}

// { answers, pcm }: what the Hearsay 1000 answered to the script, and its 48 kHz samples.
export function hearsay(script, { busHz = BUS_HZ, renderEvery = 1, firstStamp = 0 } = {}) {
  const pcm = path.join(workDir, 'hearsay.pcm');
  const answers = run(built.hearsay, [busHz, renderEvery, firstStamp, pcm].map(String), `${script.join('\n')}\n`).trim();
  return { answers: answers ? answers.split('\n') : [], pcm: samplesOf(pcm) };
}

// { left, right }: 48 kHz samples of a script of { cycle, address, value } that ends at its last cycle.
export function digimax(script, { busHz = BUS_HZ, firstStamp = 0, renderEvery = 1 } = {}) {
  const pcm = path.join(workDir, 'digimax.pcm');
  const lines = script.map((w) => `${w.cycle} ${w.address} ${w.value}\n`).join('');
  run(built.digimax, [busHz, firstStamp, renderEvery, pcm].map(String), lines);
  const frames = samplesOf(pcm);
  const side = (offset) => Int16Array.from({ length: frames.length / 2 }, (_, n) => frames[2 * n + offset]);
  return { left: side(0), right: side(1) };
}

// The keys that each of the C64's scans found down, for a script of { us, midi: [type, channel, data1, data2] },
// { us, unplug: true }, { us, readStatus: true }, { us, scan: true }
// and { us, readRow: row }, one read that counts as a scan of its own.
export function keyboard(script, { firstStamp = 0 } = {}) {
  const line = (e) => {
    if (e.midi) return `m ${e.us} ${e.midi.join(' ')}`;
    if ('readRow' in e) return `r ${e.us} ${e.readRow}`;
    if (e.readStatus) return `t ${e.us}`;
    return `${e.unplug ? 'u' : 's'} ${e.us}`;
  };
  const inOrder = [...script].sort((a, b) => a.us - b.us);
  const scans = run(built.keyboard, [String(firstStamp)], `${inOrder.map(line).join('\n')}\n`).trim().split('\n');
  return scans.map((scan) => scan.split(' ').flatMap((row, r) =>
    [...Array(8).keys()].filter((bit) => !(parseInt(row, 16) >> bit & 1)).map((bit) => r * 8 + bit)));
}

// { writes, pcm }: the chip's register writes for a script of { us, midi: [type, channel, data1, data2] }, and its
// samples at the chip's rate up to the last message.
export function midiSynth(script) {
  const pcm = path.join(workDir, 'synth.pcm');
  const inOrder = [...script].sort((a, b) => a.us - b.us);
  const lines = inOrder.map(({ us, midi }) => `${us} ${midi.join(' ')}\n`).join('');
  const writes = run(built.synth, [pcm], lines).trim().split('\n').map((line) => line.split(' ').map(Number));
  return { writes: writes.map(([us, register, value]) => ({ us, register, value })), pcm: samplesOf(pcm) };
}

export const enginesFor = (paths) => run(built.sid, ['engine', ...paths]).trim().split('\n');

// 48 kHz samples of a script of { cycle, address, value }: from the host's renderer, or from reSID clocked by bus cycles.
export function sid(script, { how = 'play', model = 6581, busHz = BUS_HZ, firstStamp = 0, renderEvery = 1 } = {}) {
  const pcm = path.join(workDir, 'sid.pcm');
  const lines = script.map((w) => `${w.cycle} ${w.address} ${w.value}\n`).join('');
  run(built.sid, [how, model, busHz, firstStamp, renderEvery, pcm].map(String), lines);
  return samplesOf(pcm);
}
