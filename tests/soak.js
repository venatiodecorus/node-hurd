// 60-minute mixed-load soak for the Hurd port (PLAN.md L4): HTTP, fs, crypto,
// zlib, child_process, TCP. Samples RSS / active handles / requests every minute
// so a leak or a trend is visible in the log, and counts every job error.
'use strict';
const http = require('http');
const fs = require('fs');
const crypto = require('crypto');
const zlib = require('zlib');
const net = require('net');
const { spawn } = require('child_process');

const SOAK_MINUTES = Number(process.env.SOAK_MINUTES) > 0 ? Number(process.env.SOAK_MINUTES) : 60;
const DURATION_MS = SOAK_MINUTES * 60 * 1000;
const LOG = process.env.SOAK_LOG || '/opt/node/soak.log';
const TMP = '/tmp/soak';
fs.mkdirSync(TMP, { recursive: true });
fs.writeFileSync(LOG, '');
const log = (m) => fs.appendFileSync(LOG, `${new Date().toISOString()} ${m}\n`);

const counters = { http: 0, fs: 0, crypto: 0, zlib: 0, spawn: 0, tcp: 0, errors: 0 };
const errSamples = [];
function jobError(kind, err) {
  counters.errors++;
  if (errSamples.length < 10) errSamples.push(`${kind}: ${err && err.message}`);
}
const payload = crypto.randomBytes(64 * 1024);
const payloadHash = crypto.createHash('sha256').update(payload).digest('hex');

const server = http.createServer((req, res) => {
  const chunks = [];
  req.on('data', (c) => chunks.push(c));
  req.on('end', () => {
    const h = crypto.createHash('sha256').update(Buffer.concat(chunks)).digest('hex');
    res.end(h);
  });
});

// A tiny TCP echo server so the tcp job has a peer.
const echo = net.createServer((s) => s.pipe(s));

function sample(label) {
  const m = process.memoryUsage();
  const handles = process._getActiveHandles().length;
  const requests = process._getActiveRequests().length;
  log(`${label} rss=${(m.rss / 1048576).toFixed(1)}MB heap=${(m.heapUsed / 1048576).toFixed(1)}MB ` +
      `handles=${handles} requests=${requests} http=${counters.http} fs=${counters.fs} ` +
      `crypto=${counters.crypto} zlib=${counters.zlib} spawn=${counters.spawn} tcp=${counters.tcp} ` +
      `errors=${counters.errors}`);
}

const port = () => server.address().port;
function httpJob() {
  return new Promise((resolve) => {
    const req = http.request({ host: '127.0.0.1', port: port(), method: 'POST', path: '/' }, (res) => {
      let body = '';
      res.on('data', (c) => { body += c; });
      res.on('end', () => {
        if (body === payloadHash) counters.http++; else jobError('http-mismatch', new Error(body.slice(0, 40)));
        resolve();
      });
    });
    req.on('error', (e) => { jobError('http', e); resolve(); });
    req.end(payload);
  });
}
async function fsJob() {
  const p = `${TMP}/soak-${process.pid}.bin`;
  // Per-step timing: if a step ever stalls (ext2fs churn hang, see
  // results/soak-2026-12-22.md), the log names the exact operation.
  const timed = async (step, fn) => {
    const t0 = Date.now();
    const r = await fn();
    const ms = Date.now() - t0;
    if (ms > 5000) log(`fs slow step=${step} ms=${ms} iter=${counters.fs}`);
    return r;
  };
  try {
    await timed('writeFile', () => fs.promises.writeFile(p, payload));
    const back = await timed('readFile', () => fs.promises.readFile(p));
    const st = await timed('stat', () => fs.promises.stat(p));
    if (back.length !== payload.length || st.size !== payload.length) throw new Error('size mismatch');
    await timed('unlink', () => fs.promises.unlink(p));
    counters.fs++;
  } catch (e) { jobError('fs', e); }
}
async function cryptoJob() {
  try {
    const k = await crypto.webcrypto.subtle.digest('SHA-256', payload);
    const h = Buffer.from(k).toString('hex');
    if (h !== payloadHash) throw new Error('webcrypto hash mismatch');
    crypto.pbkdf2Sync('soak', 'salt', 2000, 32, 'sha256');
    counters.crypto++;
  } catch (e) { jobError('crypto', e); }
}
async function zlibJob() {
  try {
    const gz = zlib.gzipSync(payload);
    const back = zlib.gunzipSync(gz);
    if (!back.equals(payload)) throw new Error('zlib roundtrip mismatch');
    counters.zlib++;
  } catch (e) { jobError('zlib', e); }
}
function spawnJob() {
  return new Promise((resolve) => {
    const c = spawn(process.execPath, ['-p', '40+2'], { stdio: ['ignore', 'pipe', 'pipe'] });
    let out = '';
    c.stdout.on('data', (d) => { out += d; });
    c.on('close', (code) => {
      if (code === 0 && out.trim() === '42') counters.spawn++; else jobError('spawn', new Error(`code=${code} out=${out.trim()}`));
      resolve();
    });
    c.on('error', (e) => { jobError('spawn', e); resolve(); });
  });
}
function tcpJob() {
  return new Promise((resolve) => {
    const s = net.connect(echo.address().port, '127.0.0.1');
    let got = Buffer.alloc(0);
    s.on('connect', () => s.write(payload));
    s.on('data', (d) => { got = Buffer.concat([got, d]); if (got.length >= payload.length) s.end(); });
    s.on('close', () => {
      if (got.equals(payload)) counters.tcp++; else jobError('tcp', new Error(`got ${got.length}`));
      resolve();
    });
    s.on('error', (e) => { jobError('tcp', e); resolve(); });
  });
}

const chains = {
  http: async (until) => { while (Date.now() < until) await httpJob(); },
  fs: async (until) => { while (Date.now() < until) { await fsJob(); await new Promise((r) => setTimeout(r, 50)); } },
  crypto: async (until) => { while (Date.now() < until) { await cryptoJob(); await new Promise((r) => setImmediate(r)); } },
  zlib: async (until) => { while (Date.now() < until) { await zlibJob(); await new Promise((r) => setImmediate(r)); } },
  spawn: async (until) => { while (Date.now() < until) { await spawnJob(); await new Promise((r) => setTimeout(r, 500)); } },
  tcp: async (until) => { while (Date.now() < until) await tcpJob(); },
};

echo.listen(0, '127.0.0.1', () => {
  server.listen(0, '127.0.0.1', () => {
    const start = Date.now();
    const until = start + DURATION_MS;
    log(`soak start pid=${process.pid} node=${process.version} minutes=${SOAK_MINUTES} httpPort=${port()} echoPort=${echo.address().port}`);
    sample('sample');
    const sampler = setInterval(() => sample('sample'), 60 * 1000);
    // Watchdog: a job that never resolves (e.g. a stalled loopback connect) must
    // not hang the soak forever -- exit non-zero so the done marker still appears.
    setTimeout(() => {
      log(`WATCHDOG: chains did not finish 2 minutes after the deadline ${JSON.stringify(counters)}`);
      log('SOAK FAIL');
      process.exit(2);
    }, DURATION_MS + 2 * 60 * 1000);
    Promise.all(Object.values(chains).map((f) => f(until))).then(() => {
      clearInterval(sampler);
      sample('final');
      log(`errors: ${counters.errors} ${JSON.stringify(errSamples)}`);
      log(counters.errors === 0 ? 'SOAK PASS' : 'SOAK FAIL');
      server.close(); echo.close();
      process.exit(counters.errors === 0 ? 0 : 2);
    });
  });
});
