# TeensyROM Sound Host

A [Host Extension](https://github.com/SensoriumEmbedded/TeensyROM/blob/main/docs/TR_Host_Extensions.md)
for the TeensyROM+ that plays one of these sound chips, chosen when you start it:

- the YM3526 of a Commodore Sound Expander, the FM sound cartridge, or a YM3812, in
  [emu8950](https://github.com/digital-sound-antiques/emu8950)
- the C64's own SID, a 6581 or an 8580, in [reSID](https://github.com/daglem/reSID)
- the T6721A of a Commodore Magic Voice, the speech cartridge, in a port of
  [MAME](https://github.com/mamedev/mame)'s
- the SP0256-AL2 of a Currah Speech 64, another speech cartridge, in a port of MAME's
- the SP1000 of a Hearsay 1000, a third one, written from its datasheet and a recording
- the four 8-bit DACs of a DigiMax, for digitized sound in stereo

A USB MIDI controller can play the Sound Expander's software, or the YM3812 by itself.

The sound comes out of a USB audio dongle plugged into the TeensyROM+'s USB host port. The
DigiMax plays in stereo, and all the others the same on both sides.

![The TeensyROM+ flash, with the sound host in the extension slot and the six engines inside it](docs/memory-map.svg)

The host has its own slot in the TeensyROM+'s flash, beside the TeensyROM firmware. Selecting
one of its files in the menu starts the host in place of the firmware, with the RAM to itself.

## The dongle

Any USB Audio Class 1 device that plays 16-bit stereo at 48 kHz should do, which covers
most USB-C and USB-A headphone adapters. It can sit behind a USB hub, and be plugged in or
out at any time. The host unmutes it and sets its volume to 0 dB. A device that only offers
an asynchronous endpoint, as some high-end DACs do, is not used.

## The SID

The host listens to what the C64 writes to `$D400`-`$D41F` and plays it on reSID. The C64's
own SID plays as well, and answers all reads. Two kinds of write differ from the real chip:

- Writes to the RAM under the SID are played too: on the bus they look the same.
- Writes to the SID's mirrors above `$D41F` are not played, so a stereo tune's second SID
  is not heard.

## What the Sound Expander answers

| Address | Access | What |
|---|---|---|
| `$DF40` | write | OPL register select |
| `$DF50` | write | OPL data |
| `$DF60` | read | OPL status: bit 7 IRQ, bit 6 timer 1, bit 5 timer 2 |
| `$DF08`-`$DF0F` | read | The Sound Expander's full-size keyboard, eight keys to an address: a 0 bit is a key that is down |

Each also answers 128 bytes higher. VICE has the same OPL ports and mirrors. Its
keyboard ports repeat every 32 bytes, and no key there is ever down. The host leaves the rest
of IO2, and all of IO1, alone. The chip keeps its state through a C64 reset.

Newer cartridges at the same addresses, such as the FM-YAM, have a YM3812 (OPL2) instead of the
YM3526, and some owners have swapped the chip. It adds three waveforms, and music made for it sounds wrong without them. Put
`3812` in the file's name to get that chip.

### A MIDI controller as its keyboard

Commodore sold a 61-key keyboard that plugged into the Sound Expander. A USB MIDI controller takes its
place. Put it on a USB hub together with the dongle, and load software that reads the keyboard, such as
Commodore's own, [sfx.d64.gz](https://ftp.funet.fi/pub/cbm/demodisks/c64/sfx/). Versions patched for the
FM-YAM may not read it.

- The keys are MIDI's notes 36 to 96, which is where a 61-key controller starts out. Others play nothing.
- All channels play, except 10, the one for percussion.
- The sustain pedal works. The keyboard has no velocity, so all notes are equally loud.
- Commodore's software looks at the keys some 20 to 80 times a second, depending on its tempo. A note too
  short for that is held until it has been seen.

## A MIDI synthesizer

The host also plays a YM3812 straight from a USB MIDI controller, with no C64 software. Start a `.sfx`
file whose name begins with `midi`, such as `midi.sfx`. The C64 restarts to BASIC and takes no part.

- Nine notes sound at once, over all channels together. A tenth takes the place of the oldest.
- A program change picks the sound: one for each of General MIDI's sixteen families of eight programs,
  so programs 1 to 8 are the same piano.
- Channel 10 plays drums, on General MIDI's notes 35 to 52, 55, 57 and 59.
- It follows velocity, the sustain pedal, the channel volume, and pitch bend over two semitones.

## The Magic Voice

The C64 starts through the module's own ROM, which adds `SAY`, `RATE`, `VOC` and `RDY` to
BASIC:

```
SAY "COMMODORE"
FOR I=0 TO 234:SAY I:NEXT
```

The ROM is not part of this project. Dump it from your module, or download
[251476.bin](https://www.zimmers.net/anonftp/pub/cbm/schematics/cartridges/c64/magic-voice/251476.bin),
16384 bytes, and give its name the ending `.mgv`.

The module answers at `$DF80`-`$DFFF`. Nothing can be plugged into its cartridge port yet, so games
on cartridge do not speak. A C64 reset restarts the module too, as on the real one.

## The Speech 64

The cartridge adds `INIT`, `SAY`, `KON`, `KOFF` and `BYE` to BASIC. `INIT` comes first:

```
INIT
SAY "HELLO"
```

The cartridge ends each of its commands as a `REM`, so BASIC skips anything after it on the same line.

Its chip answers at `$DE00`-`$DEFF`. Bit 0 of the address picks the voice, high or low. A write's
bits 0-5 are the allophone and bit 7 raises the pitch. Bit 7 of a read is set when the chip is
ready for the next one.

It needs two ROMs, which are not part of this project:

- **the cartridge's own**, 8192 bytes at `$A000`-`$BFFF`. We know of no download, so dump it
  from your cartridge: reading `$A7F0` once switches it in, and reading it again switches it out.
- **the SP0256-AL2's**, 2048 bytes:
  [al2.bin](http://spatula-city.org/~im14u2c/sp0256-al2/) from Joseph Zbiciak's page, where it is
  distributed with the permission of Microchip, who hold the copyright.

Join them into one file, the cartridge's first:

```
cat speech64.bin al2.bin > speech.s64          # macOS, Linux
copy /b speech64.bin+al2.bin speech.s64        # Windows
```

## The Hearsay 1000

The host plays the cartridge's speech. It does not hear: programs that listen for a spoken word
get silence.

The ROM is not part of this project, and we know of no download. Dump it from your cartridge with a
machine language monitor, since the ROM takes the place of BASIC: read `$DF40` once, save the 16384
bytes at `$8000`-`$BFFF`, and give the file a name ending in `.hsy`.
The C64 starts to BASIC as usual, and the cartridge's own disk software does the rest.

| Address | What an access does |
|---|---|
| `$DF40`-`$DF7F` | switches the ROM in at `$8000`-`$BFFF` |
| `$DE00`-`$DEFF` | switches the ROM out |
| `$DF84` | writes the chip's control register, or reads its status |
| `$DF85` | selects one of the chip's parameters |
| `$DF86`, `$DF87` | writes that parameter, and moves on to the next. The address is the ninth, lowest bit of a filter coefficient. |

The chip's datasheet leaves out the sounds that go into its filter. The one that the cartridge's own
speech uses for voices, the level of the noise, the chip's clock and the cartridge's low-pass are
measured from a recording. The chip's other four voices are read off drawings in a
[thesis](https://pure.tue.nl/ws/portalfiles/portal/46738541/296078-1.pdf) from Eindhoven.

## The DigiMax

The [DigiMax](https://c64os.com/buyersguide/digimax) is a board for the C64's user port. The host
needs nothing plugged in there: it listens to what the C64 writes to the port. The cartridge version
of the board works too, at `$DE00`. These are the only writes it plays:

| DAC | Side | User port, `$DD00` bits 3 and 2, then the level to `$DD01` | Cartridge |
|---|---|---|---|
| A | left | `10` | `$DE00` |
| B | right | `11` | `$DE01` |
| C | right | `00` | `$DE02` |
| D | left | `01` | `$DE03` |

The sides are those of the
[designer's test program](https://gitlab.com/VanessaE/dac-projects/-/blob/main/DigiMAX/DigiMAX%20Mk1/mk1-channel-test.bas).
The Mk2 board's automatic switching between channels, and its inputs, are not there. Writes to the RAM
under these addresses are played too: on the bus they look the same.

Many DigiMax programs, such as Modplay 64 and GeoRAM Digi, also want a memory expansion in the cartridge port,
where the TeensyROM+ is. The sound host has none, so those do not run with it.

## Installing and starting

You need a TeensyROM+ (PCB v0.4) with firmware 0.9.1 or later.

1. Copy the `.TRH` file and the `VMS` folder from a
   [release](https://github.com/kfox/teensyrom-sound-host/releases) to the SD card.
2. Select the `.TRH` file in the TeensyROM menu to install it. It replaces any other
   installed extension.
3. Put a file for each chip you want on the SD card. Only the name matters for the Sound
   Expander, the SID and the DigiMax, not what is in the file:

   | File | Chip |
   |---|---|
   | any name ending in `.sfx` | Sound Expander |
   | the same, with `3812` in the name, such as `3812.sfx` | Sound Expander with a YM3812 |
   | the same, with a name that begins with `midi`, such as `midi.sfx` | YM3812 played over MIDI |
   | any name ending in `.rsd` | SID 6581 |
   | the same, with `8580` in the name, such as `8580.rsd` | SID 8580 |
   | the Magic Voice's ROM, with a name ending in `.mgv` | Magic Voice |
   | the Speech 64's two ROMs, joined, with a name ending in `.s64` | Speech 64 |
   | the Hearsay 1000's ROM, with a name ending in `.hsy` | Hearsay 1000 |
   | any name ending in `.dmx` | DigiMax |

4. Select one. The C64 restarts to BASIC with that chip in place. With the Sound Expander,
   a SID or the DigiMax, a C128 restarts in 128 mode: enter `GO64` for C64 software. The Magic Voice,
   the Speech 64 and the Hearsay 1000 have not been tried on a C128.

Load your software from a drive. The TeensyROM menu button goes back to the menu, which
shows `extension host returned ($50/$<detail>)`. Read from the right, the detail's hex digits
are:

| Digits | What |
|---|---|
| 3 | the most writes that ever waited to be rendered |
| 3 | gaps in the audio: times the sound ran dry, and packets lost |
| 2 | writes lost |

With the Magic Voice, the Speech 64 and the Hearsay 1000, the first and the last are always 0. Three details mean
that the host could not start: `FFFFFFFD` when the `.mgv` or `.hsy` file is not 16384 bytes long, or the
`.s64` file is not 10240 bytes long with an SP0256-AL2's ROM at its end; `FFFFFFFE` when it could
not read `/VMS/launch.vml` from the SD card, and `FFFFFFFF` when it ran out of memory.

## Building

The host is overlaid onto the TeensyROM core's minimal sketch, so a build needs a core
checkout. `CORE_PIN` names the commit to use. The toolchain is the core's: see its
[CONTRIBUTING.md](https://github.com/SensoriumEmbedded/TeensyROM/blob/main/CONTRIBUTING.md).

```
npm test                                       # needs only Node 24 and a C++ compiler
export TR_CORE=/path/to/TeensyROM
npm run build:host -- --out build              # the .TRH
npm run build:launcher -- --out build          # the VMS folder; also needs ACME
```

## Layout

| Path | What |
|---|---|
| `SoundHost/` | The host sketch, flat because the core's `--host-sketch` does not descend into folders. `SfxDevice.h`, `OplTimers.h`, `SfxWriteQueue.h`, `MagicVoiceDevice.h`, `Speech64Device.h` and `HearsayDevice.h` run in the bus interrupt, `MidiNotes.h`, `FmSynth.h`, `FmPatches.h`, `SfxRenderer.h`, `SidRenderer.h`, `VoiceRenderer.h`, `T6721a.h`, `AllophoneRenderer.h`, `Sp0256.h`, `HearsayRenderer.h`, `Sp1000.h`, `DigiMaxRenderer.h`, `DigiMax.h`, `Resampler.h` and `AudioOutput.h` in `loop()`, and `SpeechPort.h`, `AllophonePort.h` and `Sp1000Port.h` join the two for the speech cartridges, as `SfxKeyboard.h` does for the Sound Expander's keys. `Speech64Roms.h` checks an `.s64` file. `UsbAudioOut.*` drives the dongle, which takes its samples from `StereoRing.h` in the USB host interrupt. |
| `tests/` | The device and renderer on a simulated C64 bus, DRO traces checked against golden renders, its keyboard played from MIDI, the MIDI synthesizer, the SID, the Magic Voice, the Speech 64, the Hearsay 1000, the DigiMax, and the audio output |
| `tools/` | Wrappers around the core's build |

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md), and [SECURITY.md](SECURITY.md) for security problems.

## License

The host's own code is MIT, see [LICENSE.md](LICENSE.md), except `T6721a.h`, `Sp0256.h`,
`SidRenderer.h` and `tests/sid_harness.cpp`. The last two and reSID are under the GNU General Public License,
version 2 or later, [SoundHost/LICENSE.reSID](SoundHost/LICENSE.reSID). **A built host
contains reSID, so the `.TRH` as a whole is under the GPL:** whoever passes one on also has
to offer its source.

- **reSID** 0.16 by Dag Lem: [SoundHost/README.reSID](SoundHost/README.reSID) names the files,
  the commit and the changes.
- **`emu8950` and `emuadpcm`** are MIT, from emu8950 1.2.5 (commit `9948248`), under
  [SoundHost/LICENSE.emu8950](SoundHost/LICENSE.emu8950).
- **`T6721a.h`** is under the BSD 3-Clause License, [SoundHost/LICENSE.t6721a](SoundHost/LICENSE.t6721a):
  it is ported from MAME's `t6721a.cpp` by Curt Coder.
- **`Sp0256.h`** is under the BSD 3-Clause License, [SoundHost/LICENSE.sp0256](SoundHost/LICENSE.sp0256):
  it is ported from MAME's `sp0256.cpp` by Joseph Zbiciak and Tim Lindner.
- **From [teensyrom-snoop](https://github.com/wesbiggs/teensyrom-snoop)** by Wes Biggs, MIT:
  `UsbAudioOut.*`, `UsbAudioDescriptors.h` and `StereoRing.h` are adapted from it, and reSID's
  adaptation to the Teensy and the way `SidRenderer.h` drives it come from there.
