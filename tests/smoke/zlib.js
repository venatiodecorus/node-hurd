// zlib and brotli round trips, sync and streaming.
'use strict';
const assert = require('node:assert');
const zlib = require('node:zlib');

const text = 'smoke '.repeat(10000);
assert.strictEqual(zlib.inflateSync(zlib.deflateSync(text)).toString(), text);
assert.strictEqual(zlib.brotliDecompressSync(zlib.brotliCompressSync(text)).toString(), text);
const gz = zlib.gzipSync(text);
const out = [];
zlib.createGunzip().on('data', (c) => out.push(c)).on('end', () => {
  try {
    assert.strictEqual(Buffer.concat(out).toString(), text);
    console.log('zlib: ok');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
}).end(gz);
