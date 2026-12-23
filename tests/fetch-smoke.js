// fetch to loopback: the prior art failed here with ENOPROTOOPT (pfinet vs
// TCP_KEEP* during connect). undici enables keep-alive by default.
const http = require('node:http');
const server = http.createServer((req, res) => res.end('hello-hurd'));
server.listen(0, '127.0.0.1', async () => {
  const port = server.address().port;
  try {
    const r = await fetch(`http://127.0.0.1:${port}/`);
    const body = await r.text();
    console.log('fetch status:', r.status, 'body:', body);
    if (r.status !== 200 || body !== 'hello-hurd') process.exit(1);
    server.close(() => process.exit(0));
  } catch (e) {
    console.error('fetch failed:', e.cause?.code || e.message);
    process.exit(1);
  }
});
