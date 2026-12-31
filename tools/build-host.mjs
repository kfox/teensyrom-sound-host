// SPDX-License-Identifier: MIT
//
// Builds the sound host and packages it as a .TRH, with the core's own build:
//
//   TR_CORE=<TeensyROM checkout> npm run build:host -- [--out <dir>] [--tag <name>]
//
// Further arguments go to the core's tools/build-firmware.mjs.
import path from 'node:path';
import { coreRoot, repo, runCoreTool } from './lib/core.mjs';

runCoreTool(coreRoot(), 'build-firmware.mjs', [
  '--target', 'tr-plus',
  '--host-sketch', path.join(repo, 'SoundHost'),
  '--host-profile', 'standalone',
  '--host-usbhost', '--host-usbhost-iso', '--host-bus-snoop', '--host-code-kib', '96',
  ...process.argv.slice(2),
]);
