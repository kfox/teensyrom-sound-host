# Contributing

Bug reports from real hardware are as welcome as code. For a new chip, open a feature request
first: the host has a code limit of 96 KiB and every engine shares it.

## Building and testing

The README's [Building](README.md#building) section has the commands. Run `npm test` for every
change, and `npm run build:host` for one under `SoundHost/`.

- **Code on the bus path has about 1 µs per cycle.** The TeensyROM's
  [Constraints.md](https://github.com/SensoriumEmbedded/TeensyROM/blob/main/docs/Architecture/Constraints.md)
  applies here in full.
- **The golden hashes in the tests stand for the sound.** If one changes, say why in the commit.
- **Third-party files stay as released**, with their license beside them. Say where new ones come
  from, at which commit, and under which license.
- **No ROMs or other copyrighted data**, in the repository, its tests or an issue.

## Pull requests

`main` takes changes only through a pull request whose checks pass, with signed commits. A pull
request that needs a change in the TeensyROM core links to that change there, and moves `CORE_PIN`
to a commit that has it.

## Releasing

1. Push a signed tag on `main`: `git tag -s v0.1.0 -m v0.1.0 && git push origin v0.1.0`.
2. The Release workflow builds the host against `CORE_PIN` and drafts a release with a `.zip`, the
   source of the TeensyROM core and the Teensy libraries, and the checksums.
3. Install the `.TRH` from the draft on a TeensyROM+, start each engine, then publish the release.

A `v` tag cannot be moved or deleted once pushed. If the draft turns out bad, use the next number.

By contributing you agree to license your work under the license of the files it changes, as the
README's [License](README.md#license) section lists them.
