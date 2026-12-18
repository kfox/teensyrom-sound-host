// SPDX-License-Identifier: MIT
// The TeensyROM checkout this host builds against, named by TR_CORE.
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';

export const repo = path.resolve(import.meta.dirname, '..', '..');

export function coreRoot() {
  if (!process.env.TR_CORE) {
    throw new Error('Set TR_CORE to a TeensyROM checkout at the commit in CORE_PIN.');
  }
  const root = path.resolve(process.env.TR_CORE);
  if (!fs.existsSync(path.join(root, 'tools', 'build-firmware.mjs'))) {
    throw new Error(`TR_CORE is not a TeensyROM checkout: ${root}`);
  }
  warnUnlessPinned(root);
  return root;
}

function warnUnlessPinned(root) {
  const pin = fs.readFileSync(path.join(repo, 'CORE_PIN'), 'utf8').trim();
  const head = spawnSync('git', ['-C', root, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).stdout?.trim();
  if (head !== pin) console.warn(`warning: TR_CORE is at ${head || 'an unknown commit'}, not CORE_PIN ${pin}`);
}

export function runCoreTool(root, script, args) {
  const ran = spawnSync(process.execPath, [path.join(root, 'tools', script), ...args], { stdio: 'inherit' });
  if (ran.status !== 0) process.exit(ran.status ?? 1);
}
