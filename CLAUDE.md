# CLAUDE.md

Guidance for Claude Code in this repository. Start with [README.md](README.md).

The sound host runs in place of the TeensyROM+ main image and inherits the core's PHI2
interrupt, so the core's `docs/Architecture/Constraints.md` applies here in full. Read it
before changing anything in `SoundHost/`.

## Gates

| Gate | When |
|---|---|
| `npm test` | always |
| `npm run build:host` | any change under `SoundHost/` or to `CORE_PIN`; show the memory report |
| `npm run build:launcher` | a change to `tools/build-launcher.mjs` or to `CORE_PIN` |

## Rules that bite hardest

- **`SfxDevice.h`, `OplTimers.h`, `SfxWriteQueue.h`, `MagicVoiceDevice.h`, `Speech64Device.h`,
  `HearsayDevice.h` and the bus sides of `SfxKeyboard.h`, `SpeechPort.h`, `AllophonePort.h` and `Sp1000Port.h` run on the bus path**, in a cycle of about 1 µs. No flash, no SD, no USB, no loops.
- **The host's code is limited to 96 KiB of ITCM.** Mark thread-mode code that runs once
  `FLASHMEM`.
- **`StereoRing::readPacket()` runs in the USB host interrupt**, once a millisecond. No flash,
  no SD.
- **The vendored emu8950 files stay as released.** Update them as a set, with the commit
  named in the README.
- **A change to reSID's files goes into `SoundHost/README.reSID`** in the same commit, as its
  license asks.
- **The cartridges' and speech chips' ROMs are not ours.** Never commit one, nor speech data taken
  from it. The README links to a download where there is one.
- **A new engine gets its own box in `docs/memory-map.svg`** and its own README section.
- **`SnoopWrites()` in `SoundHost.ino` runs on every bus cycle** when the SID or the DigiMax plays.
- **A changed golden hash means the sound changed.** Say why in the commit that changes it.
- **Core changes go to the TeensyROM repository.** Update `CORE_PIN` here in the commit
  that needs them.

## High-risk paths

- `SoundHost/SoundHost.ino` — the bus handlers and the hand-back to the menu
- `SoundHost/SfxDevice.h` — runs on the PHI2 path
- `SoundHost/OplTimers.h` — runs on the PHI2 path
- `SoundHost/SfxWriteQueue.h` — shared between the PHI2 interrupt and `loop()`
- `SoundHost/SfxKeyboard.h` — shared between the PHI2 interrupt and `loop()`
- `SoundHost/MagicVoiceDevice.h` — runs on the PHI2 path
- `SoundHost/SpeechPort.h` — shared between the PHI2 interrupt and `loop()`
- `SoundHost/Speech64Device.h` — runs on the PHI2 path
- `SoundHost/AllophonePort.h` — shared between the PHI2 interrupt and `loop()`
- `SoundHost/HearsayDevice.h` — runs on the PHI2 path
- `SoundHost/Sp1000Port.h` — shared between the PHI2 interrupt and `loop()`
- `.github/workflows/**` — decides whether a PR may merge
- `.github/actions/**` — builds what CI checks and what a release ships
