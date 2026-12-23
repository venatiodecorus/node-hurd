// execSync, spawnSync exit status, and spawn with stdin/stdout pipes.
'use strict';
const assert = require('node:assert');
const { execSync, spawn, spawnSync } = require('node:child_process');

assert.strictEqual(execSync('echo exec-ok').toString(), 'exec-ok\n');
assert.strictEqual(spawnSync('/bin/sh', ['-c', 'exit 7']).status, 7);
const child = spawn('/bin/sh', ['-c', 'cat']);
let out = '';
child.stdout.on('data', (c) => (out += c));
child.on('close', (code) => {
  try {
    assert.strictEqual(code, 0);
    assert.strictEqual(out, 'feed-ok\n');
    console.log('child_process: ok (execSync, spawnSync status, spawn pipes)');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
});
child.on('error', (err) => { console.error(err); process.exitCode = 1; });
child.stdin.end('feed-ok\n');
