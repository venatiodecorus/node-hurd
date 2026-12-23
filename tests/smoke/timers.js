// setTimeout, setImmediate and setInterval fire; setTimeout(50) does not fire early.
'use strict';
const assert = require('node:assert');

const start = process.hrtime.bigint();
let ticks = 0;
const interval = setInterval(() => ++ticks, 5);
setTimeout(() => {
  try {
    const ms = Number(process.hrtime.bigint() - start) / 1e6;
    assert(ms >= 45, `setTimeout(50) fired after ${ms}ms`);
    assert(ticks >= 1, 'setInterval did not fire');
    clearInterval(interval);
    setImmediate(() => {
      assert(Number(process.hrtime.bigint() - start) / 1e6 >= 45);
      console.log(`timers: ok (setTimeout(50) fired after ${ms.toFixed(1)}ms)`);
    });
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
}, 50);
