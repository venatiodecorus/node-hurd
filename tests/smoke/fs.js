// Synchronous and streaming file operations.
'use strict';
const assert = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'node-smoke-'));
const file = path.join(dir, 'a.txt');
fs.writeFileSync(file, 'smoke\n');
assert.strictEqual(fs.readFileSync(file, 'utf8'), 'smoke\n');
fs.renameSync(file, path.join(dir, 'b.txt'));
const st = fs.statSync(path.join(dir, 'b.txt'));
assert.strictEqual(st.size, 6);
fs.mkdirSync(path.join(dir, 'sub'));
assert.deepStrictEqual(fs.readdirSync(dir).sort(), ['b.txt', 'sub']);
const src = fs.createReadStream(path.join(dir, 'b.txt'));
const dst = fs.createWriteStream(path.join(dir, 'c.txt'));
src.pipe(dst);
dst.on('finish', () => {
  try {
    assert.strictEqual(fs.readFileSync(path.join(dir, 'c.txt'), 'utf8'), 'smoke\n');
    fs.rmSync(dir, { recursive: true });
    console.log('fs: ok');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
});
