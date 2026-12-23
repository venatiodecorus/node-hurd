// HTTP server + http.get client, then fetch() (undici) against the same server.
'use strict';
const assert = require('node:assert');
const http = require('node:http');

const server = http.createServer((req, res) => {
  res.end(`hello ${req.url}`);
});

server.listen(0, '127.0.0.1', async () => {
  const { port } = server.address();
  try {
    const viaGet = await new Promise((resolve, reject) => {
      http.get(`http://127.0.0.1:${port}/get`, (res) => {
        let body = '';
        res.setEncoding('utf8');
        res.on('data', (c) => (body += c));
        res.on('end', () => resolve(body));
      }).on('error', reject);
    });
    assert.strictEqual(viaGet, 'hello /get');

    const res = await fetch(`http://127.0.0.1:${port}/fetch`);
    assert.strictEqual(res.status, 200);
    assert.strictEqual(await res.text(), 'hello /fetch');

    console.log('http: ok (http.get and fetch)');
  } catch (err) {
    console.error(err);
    process.exitCode = 1;
  } finally {
    server.close();
  }
});
