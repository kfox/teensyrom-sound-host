// SPDX-License-Identifier: MIT
//
// Builds the SD card folder that starts the sound host when a .sfx, .rsd, .mgv, .s64, .hsy or .dmx file is selected:
//
//   TR_CORE=<TeensyROM checkout> npm run build:launcher -- [--out <dir>]
//
// The TeensyROM menu starts an installed host only through a module package. The
// core's example module fills that role: it asks for no services, and the sound
// host never loads it.
import path from 'node:path';
import { coreRoot, runCoreTool } from './lib/core.mjs';

const core = coreRoot();
runCoreTool(core, 'build-extension.mjs', [
  '--id', 'SOUNDHOST',
  '--extensions', 'sfx,rsd,mgv,s64,hsy,dmx',
  '--services', '0',
  '--source', path.join(core, 'vm', 'hello', 'hello.cpp'),
  '--client-source', path.join(core, 'Source', 'C64', 'VMHello', 'vmhello.a'),
  ...process.argv.slice(2),
]);
