// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';

import { OPL_HZ, describeAudio, onRing, plugIn, resample, ringText } from './lib/bench.mjs';

const CHIP_HZ = OPL_HZ / 72, USB_HZ = 48000;

const sine = (hz, samples, peak = 16000) =>
  Int16Array.from({ length: samples }, (_, n) => Math.round(peak * Math.sin(2 * Math.PI * hz * n / CHIP_HZ)));

const SETTLING = 32;

// Fits a sine of a known frequency by least squares; what is left over is noise.
function levels(samples, hz) {
  const settled = samples.subarray(SETTLING);
  let ss = 0, cc = 0, sc = 0, sy = 0, cy = 0;
  settled.forEach((y, n) => {
    const [s, c] = [Math.sin(2 * Math.PI * hz * n / USB_HZ), Math.cos(2 * Math.PI * hz * n / USB_HZ)];
    ss += s * s; cc += c * c; sc += s * c; sy += s * y; cy += c * y;
  });
  const det = ss * cc - sc * sc;
  const [a, b] = [(sy * cc - cy * sc) / det, (cy * ss - sy * sc) / det];
  const noise = settled.reduce((sum, y, n) =>
    sum + (y - a * Math.sin(2 * Math.PI * hz * n / USB_HZ) - b * Math.cos(2 * Math.PI * hz * n / USB_HZ)) ** 2, 0);
  const peak = Math.hypot(a, b);
  return { peak, noiseDb: 10 * Math.log10(noise / settled.length / (peak * peak / 2)) };
}

test('the output runs at exactly 48 kHz of the chip\'s own time', () => {
  const seconds = 20;
  const { length } = resample(new Int16Array(Math.round(CHIP_HZ * seconds)));
  assert.ok(Math.abs(length - USB_HZ * seconds) <= 1, `${length} samples`);
});

for (const hz of [100, 1000, 5000, 10000, 15000]) {
  test(`a ${hz} Hz tone keeps its pitch and level`, () => {
    const { peak, noiseDb } = levels(resample(sine(hz, 50_000)), hz);
    assert.ok(Math.abs(20 * Math.log10(peak / 16000)) < 0.5, `${20 * Math.log10(peak / 16000)} dB`);
    assert.ok(noiseDb < -65, `noise at ${noiseDb} dB`);
  });
}

test('a constant level comes out unchanged', () => {
  const out = resample(new Int16Array(5000).fill(-12345)).subarray(SETTLING);
  assert.ok(out.every((level) => level === -12345));
});

test('a full-scale square wave clips instead of wrapping', () => {
  const square = Int16Array.from({ length: 5000 }, (_, n) => (n % 100 < 50 ? 32767 : -32768));
  const out = resample(square);
  const settled = out.subarray(SETTLING);
  const wrapped = settled.filter((level, n) => settled[n - 1] * settled[n + 1] > 0 && level * settled[n - 1] < 0).length;
  assert.equal(Math.max(...out), 32767);
  assert.equal(Math.min(...out), -32768);
  assert.equal(wrapped, 0);
});

const TARGET = 192, LIMIT = 384;

test('playback waits for the target, then plays every sample in order', () => {
  assert.deepEqual(onRing([`p 1 ${TARGET - 1}`, 'g 2', `p ${TARGET} 1`, 'g 3', 'g 2', 'u']),
    [[0, 0], [1, 2, 3], [4, 5], [0]]);
});

test('an underrun holds the last sample, counts once, and waits for the target again', () => {
  assert.deepEqual(onRing([`p 1 ${TARGET}`, `g ${TARGET - 1}`, 'g 3', 'g 1', 'u', `p 500 ${TARGET - 1}`, 'g 1', 'p 900 1', 'g 2', 'u']).slice(1),
    [[192, 192, 192], [192], [1], [192], [500, 501], [1]]);
});

test('each side plays its own samples, and holds its own when the ring runs dry', () => {
  const packets = ringText([`s 258 -2 ${TARGET}`, `g ${TARGET}`, 'g 1']);
  assert.deepEqual(new Set(packets.flatMap((line) => line.split(' '))), new Set(['258/-2']));
});

test('a backlog is dropped, and the target awaited again', () => {
  assert.deepEqual(onRing([`p 1 ${LIMIT}`, 'g 1']), [[1]]);
  assert.deepEqual(onRing([`p 1 ${LIMIT + 1}`, 'g 1', `p 1000 ${TARGET}`, 'g 1', 'u']), [[0], [1000], [0]]);
});

test('a backlog dropped while playing is not an underrun', () => {
  assert.deepEqual(onRing([`p 1 ${TARGET}`, 'g 1', `p 1 ${LIMIT}`, 'g 1', 'u']), [[1], [1], [0]]);
});

test('samples from before the stream started are not played', () => {
  assert.deepEqual(onRing(['p 1 5000', 'g 1', `p 6000 ${TARGET}`, 'g 2']), [[0], [6000, 6001]]);
});

test('a stream that starts on a full ring never runs dry, whenever its blocks fall due', () => {
  const block = 64 / CHIP_HZ * 1000, phases = 16, packetsAtOnce = 3;
  for (let phase = 0; phase < phases; phase++) {
    const script = ['p 1 5000', ...Array(packetsAtOnce).fill('g 48')];
    let blocks = 0, samples = 0;
    for (let ms = 1; ms < 1000; ms++) {
      for (; (blocks + 1 - phase / phases) * block <= ms; blocks++) {
        const due = Math.floor((blocks + 1) * block * 48) - samples;
        script.push(`p 1 ${due}`);
        samples += due;
      }
      script.push('g 48');
    }
    assert.deepEqual(onRing([...script, 'u']).at(-1), [0], `block phase ${phase}/${phases}`);
  }
});

const CONTROL = 1, STREAMING = 2;
const ISO_ADAPTIVE = 0x09, ISO_ASYNC = 0x05, OUT = 0x01, IN = 0x82;
const le16 = (value) => [value & 0xFF, value >> 8];
const le24 = (value) => [value & 0xFF, value >> 8 & 0xFF, value >> 16];
const descriptor = (...body) => [body.length + 1, ...body];
const interfaceOf = (number, alternate, subclass) => descriptor(4, number, alternate, 1, 1, subclass, 0, 0);
const inputTerminal = (id) => descriptor(0x24, 2, id, ...le16(0x0101), 0, 2, ...le16(3), 0, 0);
const outputTerminal = (id, source) => descriptor(0x24, 3, id, ...le16(0x0302), 0, source, 0);
const mixer = (id, ...sources) => descriptor(0x24, 4, id, sources.length, ...sources, 2, ...le16(3), 0, 0, 0);
const featureUnit = (id, source, ...controls) => descriptor(0x24, 6, id, source, 1, ...controls, 0);

const RANGE = 0;
const setting = ({ number = 1, alternate = 1, endpoint = OUT, attributes = ISO_ADAPTIVE, packet = 192,
  channels = 2, bits = 16, bytes = bits / 8, rates = [48000], rateType = rates.length, tag = 1 } = {}) => [
  interfaceOf(number, alternate, STREAMING),
  descriptor(0x24, 1, 1, 1, ...le16(tag)),
  descriptor(0x24, 2, 1, channels, bytes, bits, rateType, ...rates.flatMap(le24)),
  descriptor(5, endpoint, attributes, ...le16(packet), 1, 0, 0),
  descriptor(0x25, 1, 1, 0, ...le16(0)),
].flat();

const MUTE = 1, VOLUME = 2;
const control = (...units) => [interfaceOf(0, 0, CONTROL), descriptor(0x24, 1, ...le16(0x100), ...le16(0), 1, 1), inputTerminal(1), ...units].flat();
const dongle = control(featureUnit(2, 1, MUTE, VOLUME, VOLUME), outputTerminal(3, 2));
const idle = interfaceOf(1, 0, STREAMING);

test('a dongle\'s playback setting is found, with its mute and volume', () => {
  assert.equal(describeAudio([...dongle, ...idle, ...setting()]), 'interface 1 alternate 1 endpoint 1 unit 2 mute=0 volume=1,2');
});

test('the setting that fits is chosen from several', () => {
  const settings = [
    setting({ alternate: 1, bits: 24, packet: 288 }),
    setting({ alternate: 2, channels: 1, packet: 96 }),
    setting({ alternate: 3, rates: [44100] }),
    setting({ alternate: 4, rates: [44100, 48000], packet: 200 }),
  ].flat();
  assert.match(describeAudio([...dongle, ...idle, ...settings]), /^interface 1 alternate 4 /);
});

test('a range of rates counts when 48 kHz is inside it', () => {
  assert.match(describeAudio(setting({ rates: [8000, 48000], rateType: RANGE })), /alternate 1/);
  assert.equal(describeAudio(setting({ rates: [8000, 44100], rateType: RANGE })), 'none');
});

for (const [what, options] of [
  ['a microphone', { endpoint: IN }],
  ['an asynchronous endpoint', { attributes: ISO_ASYNC }],
  ['a packet too small for a millisecond', { packet: 188 }],
  ['a compressed format', { tag: 2 }],
  ['a bulk endpoint', { attributes: 2 }],
  ['mono', { channels: 1 }],
  ['12 bits in two bytes', { bits: 12, bytes: 2 }],
  ['16 bits in three bytes', { bytes: 3 }],
]) {
  test(`${what} is not a playback setting`, () => assert.equal(describeAudio([...dongle, ...idle, ...setting(options)]), 'none'));
}

test('the feature unit is found behind a mixer, and not on the microphone\'s path', () => {
  const units = control(inputTerminal(9), featureUnit(8, 9, MUTE | VOLUME, 0, 0), mixer(5, 9, 1), featureUnit(6, 5, 0, MUTE, MUTE), outputTerminal(7, 6));
  assert.match(describeAudio([...units, ...setting()]), /unit 6 mute=1,2 volume$/);
});

test('a master control is used instead of the channels\'', () => {
  const both = MUTE | VOLUME;
  assert.match(describeAudio([...control(featureUnit(2, 1, both, both, both)), ...setting()]), /unit 2 mute=0 volume=0$/);
});

test('the name of a feature unit is not read as a channel\'s controls', () => {
  const NAME = 3, mono = descriptor(0x24, 6, 2, 1, 1, 0, MUTE | VOLUME, NAME);
  assert.match(describeAudio([...control(mono), ...setting()]), /unit 2 mute=1 volume=1$/);
});

test('the feature unit is found behind an extension unit', () => {
  const extension = descriptor(0x24, 8, 5, ...le16(0), 1, 1, 2, ...le16(3), 0, 1, 0, 0);
  assert.match(describeAudio([...control(extension, featureUnit(6, 5, MUTE, 0, 0)), ...setting()]), /unit 6 mute=0 volume$/);
});

test('a list that claims more entries than its descriptor holds ends with the descriptor', () => {
  const overlong = descriptor(0x24, 4, 5, 200, 9, 9);
  assert.match(describeAudio([...control(featureUnit(6, 5, MUTE, 0, 0), overlong), ...setting()]), /unit 0 mute volume$/);
  const ENDPOINTS = 7 + 7;
  for (const rateType of [RANGE, 200]) {
    assert.equal(describeAudio(setting({ rates: [8000], rateType }).slice(0, -ENDPOINTS)), 'none');
  }
});

test('units that feed each other in a circle end the search', () => {
  assert.match(describeAudio([...control(mixer(4, 1, 5), mixer(5, 4)), ...setting()]), /unit 0 mute volume$/);
});

test('a configuration cut short anywhere is read without overrunning it', () => {
  const whole = [...dongle, ...idle, ...setting()];
  for (let length = 2; length < whole.length; length++) describeAudio(whole.slice(0, length));
});

const SELECT = '01:0b:0001', RATE = '22:01:0100', LOUDEST = 'a1:83:0201';
const SELECTED = `${SELECT} 0001`, RATE_SET = `${RATE} 0001 80 bb 00`, STARTED = 'start 1 192';
const volume = (channel, ...level) => `21:01:020${channel} 0200 ${level.join(' ')}`;
const UNMUTED = '21:01:0100 0200 00';
const playable = [...dongle, ...idle, ...setting()];

test('a dongle is selected, given its rate, turned up to 0 dB and unmuted', () => {
  assert.deepEqual(plugIn([playable], { loudest: 0x600 }),
    [SELECTED, RATE_SET, STARTED, `${LOUDEST} 0200`, volume(1, '00', '00'), volume(2, '00', '00'), UNMUTED, 'stop']);
});

test('a dongle that stays below 0 dB is turned up as far as it goes', () => {
  const sent = plugIn([playable], { loudest: -0x480 });
  assert.deepEqual(sent.slice(4, 6), [volume(1, '80', 'fb'), volume(2, '80', 'fb')]);
});

test('a dongle without a feature unit is only selected and given its rate', () => {
  assert.deepEqual(plugIn([[...idle, ...setting()]]), [SELECTED, RATE_SET, STARTED, 'stop']);
});

test('a refused request costs only itself', () => {
  const all = plugIn([playable]);
  assert.deepEqual(plugIn([playable], { refused: [RATE, LOUDEST, '21:01:0201', '21:01:0202'] }), all);
});

test('a dongle that refuses to be selected gets no stream', () => {
  assert.deepEqual(plugIn([playable], { refused: [SELECT] }), [SELECTED]);
});

test('unplugging stops the stream, and whatever setup was still to come', () => {
  assert.deepEqual(plugIn([playable], { refused: [RATE], unplugAfter: 2 }), [SELECTED, RATE_SET, STARTED, 'stop']);
  assert.deepEqual(plugIn([playable], { unplugAfter: 1 }), [SELECTED]);
});

test('one device\'s volume control is not taken for the next one\'s', () => {
  const recorder = [...dongle, ...setting({ endpoint: IN })];
  assert.deepEqual(plugIn([recorder, [...idle, ...setting()]]), [SELECTED, RATE_SET, STARTED, 'stop']);
});
