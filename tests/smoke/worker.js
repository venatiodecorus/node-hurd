// worker_threads: four workers run a JIT-hot loop and post results back.
'use strict';
const assert = require('node:assert');
const { Worker } = require('node:worker_threads');

const loop = `
  const { parentPort } = require('node:worker_threads');
  let sum = 0;
  for (let i = 0; i < 5e6; i++) sum += (i % 7) * 2;
  parentPort.postMessage(sum);
`;
let expected = 0;
for (let i = 0; i < 5e6; i++) expected += (i % 7) * 2;
let pending = 4;
for (let i = 0; i < 4; i++) {
  const w = new Worker(loop, { eval: true });
  w.on('message', (sum) => {
    try {
      assert.strictEqual(sum, expected);
      if (--pending === 0) console.log('worker_threads: ok (4 workers)');
    } catch (err) {
      console.error(err);
      process.exitCode = 1;
    }
  });
  w.on('error', (err) => { console.error(err); process.exitCode = 1; });
}
