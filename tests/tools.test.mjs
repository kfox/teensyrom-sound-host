// SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';

const REPO = path.join(import.meta.dirname, '..');

for (const [wrapper, coreTool] of [['build-host.mjs', 'build-firmware.mjs'], ['build-launcher.mjs', 'build-extension.mjs']]) {
  test(`${wrapper} reads a relative --out from where it was run, not from the core`, (t) => {
    const core = fs.mkdtempSync(path.join(os.tmpdir(), 'fake-core-'));
    t.after(() => fs.rmSync(core, { recursive: true, force: true }));
    fs.mkdirSync(path.join(core, 'tools'));
    fs.writeFileSync(path.join(core, 'tools', 'build-firmware.mjs'), '');   // what marks a core checkout
    fs.writeFileSync(path.join(core, 'tools', coreTool),
      "import path from 'node:path';\nconsole.log(path.resolve(process.argv.at(-1)));\n");
    const ran = spawnSync(process.execPath, [path.join(REPO, 'tools', wrapper), '--out', 'build'],
      { cwd: REPO, encoding: 'utf8', env: { ...process.env, TR_CORE: core } });
    assert.equal(ran.stdout.trim(), path.resolve(REPO, 'build'), ran.stderr);
  });
}
