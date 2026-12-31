# TeensyROM Sound Host

A [Host Extension](https://github.com/SensoriumEmbedded/TeensyROM/blob/main/docs/TR_Host_Extensions.md)
for the TeensyROM+ that answers as a Commodore Sound Expander, the YM3526 FM sound
cartridge. The FM chip runs on the TeensyROM+, in [emu8950](https://github.com/digital-sound-antiques/emu8950).

The sound comes out of a USB audio dongle plugged into the TeensyROM+'s USB host port.

## The dongle

Any USB Audio Class 1 device that plays 16-bit stereo at 48 kHz should do, which covers
most USB-C and USB-A headphone adapters. It can sit behind a USB hub, and be plugged in or
out at any time. The host unmutes it and sets its volume to 0 dB. A device that only offers
an asynchronous endpoint, as some high-end DACs do, is not used.

## What it answers

| Address | Access | What |
|---|---|---|
| `$DF40` | write | OPL register select |
| `$DF50` | write | OPL data |
| `$DF60` | read | OPL status: bit 7 IRQ, bit 6 timer 1, bit 5 timer 2 |
| `$DF08`-`$DF0F` | read | The Sound Expander's keyboard, always `$FF`: no key pressed |

Each also answers 128 bytes higher. VICE has the same OPL ports and mirrors, and also
reads `$FF` at its keyboard ports, which repeat every 32 bytes. The host leaves the rest
of IO2, and all of IO1, alone. The chip keeps its state through a C64 reset.

## Installing and starting

You need a TeensyROM+ (PCB v0.4) with firmware 0.9.1 or later.

1. Copy the `.TRH` file and the `VMS` folder from a
   [release](https://github.com/kfox/teensyrom-sound-host/releases) to the SD card.
2. Select the `.TRH` file in the TeensyROM menu to install it. It replaces any other
   installed extension.
3. Put a file with the extension `.sfx` on the SD card, with anything in it, and select
   it. The C64 restarts to BASIC with the Sound Expander in place. A C128 restarts in
   128 mode: enter `GO64` for C64 software.

Load your software from a drive. The TeensyROM menu button goes back to the menu, which
shows `extension host returned ($50/$<detail>)`. Read from the right, the detail's hex digits
are:

| Digits | What |
|---|---|
| 3 | the most writes that ever waited to be rendered |
| 3 | gaps in the audio: times the sound ran dry, and packets lost |
| 2 | writes lost |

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
| `SoundHost/` | The host sketch, flat because the core's `--host-sketch` does not descend into folders. `SfxDevice.h`, `OplTimers.h` and `SfxWriteQueue.h` run in the bus interrupt, `SfxRenderer.h`, `Resampler.h` and `AudioOutput.h` in `loop()`. `UsbAudioOut.*` drives the dongle, which takes its samples from `StereoRing.h` in the USB host interrupt. |
| `tests/` | The device and renderer on a simulated C64 bus, DRO traces checked against golden renders, and the audio output |
| `tools/` | Wrappers around the core's build |

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md), and [SECURITY.md](SECURITY.md) for security problems.

## License

MIT, see [LICENSE.md](LICENSE.md). `emu8950` and `emuadpcm` are MIT, from emu8950 1.2.5
(commit `9948248`), under [SoundHost/LICENSE.emu8950](SoundHost/LICENSE.emu8950).
`UsbAudioOut.*`, `UsbAudioDescriptors.h` and `StereoRing.h` are adapted from
[teensyrom-snoop](https://github.com/wesbiggs/teensyrom-snoop) by Wes Biggs, also MIT.
