// WebAssembly: compile and run a module that adds two 32-bit integers.
'use strict';
const assert = require('node:assert');

// (module (func (export "add") (param i32 i32) (result i32) local.get 0 local.get 1 i32.add))
const bytes = new Uint8Array([
  0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
  0x01, 0x07, 0x01, 0x60, 0x02, 0x7f, 0x7f, 0x01, 0x7f,
  0x03, 0x02, 0x01, 0x00,
  0x07, 0x07, 0x01, 0x03, 0x61, 0x64, 0x64, 0x00, 0x00,
  0x0a, 0x09, 0x01, 0x07, 0x00, 0x20, 0x00, 0x20, 0x01, 0x6a, 0x0b,
]);

(async () => {
  try {
    const { instance } = await WebAssembly.instantiate(bytes);
    assert.strictEqual(instance.exports.add(1900000000, 200000000), 2100000000);
    assert.strictEqual(instance.exports.add(-1, 1), 0);
    console.log('wasm: ok');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
})();
