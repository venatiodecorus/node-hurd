// getaddrinfo-backed lookup and the c-ares resolver.
'use strict';
const assert = require('node:assert');
const dns = require('node:dns');

(async () => {
  try {
    const local = await dns.promises.lookup('localhost');
    assert(local.address);
    const ip = await dns.promises.lookup('127.0.0.1');
    assert.strictEqual(ip.address, '127.0.0.1');
    // The stub resolver in the VM forwards to the host's resolver (10.0.2.3).
    const resolved = await dns.promises.resolve4('deb.debian.org');
    assert(resolved.length > 0);
    console.log('dns: ok (lookup, resolve4)');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  }
})();
