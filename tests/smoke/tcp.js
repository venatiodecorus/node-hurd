// TCP server and client over loopback, including a half-close reaching the peer as 'end'.
'use strict';
const assert = require('node:assert');
const net = require('node:net');

const server = net.createServer((sock) => {
  let body = '';
  sock.on('data', (c) => (body += c));
  sock.on('end', () => sock.end(`echo:${body}`));
});
server.listen(0, '127.0.0.1', () => {
  const { port } = server.address();
  const client = net.connect({ host: '127.0.0.1', port }, () => {
    client.write('hi');
    client.end();
  });
  let body = '';
  client.on('data', (c) => (body += c));
  client.on('end', () => {
    try {
      assert.strictEqual(body, 'echo:hi');
      server.close();
      console.log('tcp: ok');
    } catch (err) {
      console.error(err);
      process.exitCode = 1;
    }
  });
  client.on('error', (err) => { console.error(err); process.exitCode = 1; });
});
