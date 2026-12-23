// os module: cpus, memory, uptime, network interfaces, and process.report.
'use strict';
const assert = require('node:assert');
const os = require('node:os');

const cpus = os.cpus();
assert(cpus.length >= 1);
assert(cpus[0].model && cpus[0].speed >= 0, `cpu entry: ${JSON.stringify(cpus[0])}`);
assert(os.totalmem() > 0 && os.freemem() > 0);
assert(Number.isFinite(os.uptime()));
assert(Array.isArray(os.networkInterfaces().lo) || Array.isArray(os.networkInterfaces().eth0));
const report = process.report.getReport();
assert(report.header.glibcVersionRuntime, 'process.report glibc version');
console.log(`os: ok (${cpus.length} cpu "${cpus[0].model}", ${(os.totalmem() / 2 ** 20) | 0} MiB, glibc ${report.header.glibcVersionRuntime})`);
