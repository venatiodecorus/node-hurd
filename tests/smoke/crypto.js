// Hashing, random bytes, PBKDF2, and a TLS 1.3 handshake with an embedded self-signed
// certificate (CN and SAN 127.0.0.1, valid until 2126).
'use strict';
const assert = require('node:assert');
const crypto = require('node:crypto');
const tls = require('node:tls');

assert.strictEqual(
  crypto.createHash('sha256').update('abc').digest('hex'),
  'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
assert.notDeepStrictEqual(crypto.randomBytes(32), crypto.randomBytes(32));
assert.strictEqual(crypto.pbkdf2Sync('pw', 'salt', 1000, 16, 'sha256').length, 16);

const key = "-----BEGIN PRIVATE KEY-----\nMIIEvAIBADANBgkqhkiG9w0BAQEFAASCBKYwggSiAgEAAoIBAQC9MYiofwJG7Gok\nAk3HZ5gOgg33a81y1MBBvTksRgik1V8vVINykF1UIRogLxu8rJ2TFA5hEV7TqoPw\n7vbnOY7eWUUtlTqALWRf7Kk4kvWZ+5JVDmgE3ViZuXX5UJDAJXm4NrYrPgu/OeuR\nfMzrNppIuoJvemPiICXRawFvMpne6TccyPOsMioPK+ZsF+AlD6KIptBYxF68tST4\nsjt8gHJwrorzgMSNVFSoi5qW1Q6KqxHF4e5v9ZYCBx0u2ESCJ8OCfQM2GXx6Vc4R\najlbVxwt8S3+yE5tyaKj5gA6TpPRlHCxQlQhUQAmI3SpRThXRZXkKCf/A75LlGwa\n5mTCa/LlAgMBAAECggEAKJZVTmx85RE3zgTOgc5IESi2bVNrrkxU+GVrPAPEO/Ro\naKN1VaEB3JgDXk8s4KOZZGGjmhBbawZEKu5g+obfDvVQwXAnrjLOu0NupCvm04Nk\nR6oBB7YimUvvsq4ld4symyHln84+P+ZhkoMXBQjgPWUBsX+sqOijpFMT6jKNTwQT\nipnjySsypXizih1KrmyqjeCca5SYIGVFPM4S8CtYFvzmVjdQBmVDXulrAUylkxTQ\nDh+ebqjLOXbPJjRdz43n44CShIztqFiaOxStNbNe577/LIaDqvhxPgJMkVn0mQTA\n3wQvxfnjXH4BvIBJBa9/mu6vFLhZ/sQuZFEEMvXS4QKBgQDqJmlp/xibJoghqEqc\niVuydMRbCA/T7VIUzzRfc3H8JD60LAsiEXMgSN3Fi6qF5hEPJqqKXJJ/46nZ9PJ5\ngVqFBcBmRXl2tRK/h5MLMqL8RQ266RRh4Rara0kk1ucskit8lG/snNZ6n1U+ZzBF\nTvmrLwpUVxXVdO9jEfbMAOZ10QKBgQDO2SjAQSuWfUuYNmF7zeWcSo+rLl0zw++Q\ntiUy4CV2rxulmKlQjT7Ft/Kf8bVIlPjIOEpmPx6NZ+E8CJt+XZ+0wtlBH0jv+rLa\nwn0EN+WhlAVv1Y0sVWqlv7VrKumDCLlWE9zCdxMHRa+SgFqa2ZnVhfqe6H9O5zFd\nL0se3qws1QKBgF2K9vYXqXbiT+RSXWxoG7ARohhUAi7CUtZpaRzw/AqlWD+WkOQN\nYJb3RVIUWA2iOhJ5egxIq2ZYR5UBnJUaLlWSVKkG/F2GPXUy7nW8xwxNcgzH7RKl\nX+8fr1r+V+CgjKr6ijRW/ACFAwMpKkmmIWxYIKJNIDXkv3YuyQ/7FBbhAoGAHbtB\nDEFRzpO75ekLIgx6UHi3JdfINcSYDqjft+xX9jM9OhQzYgyrVSgXi73mXMRs7fqJ\nVyEDdzfTPBnQn909M3I+YAnrJfNW+fKynYSbURpBnc2IOTMd3S0tGnZUki0S1riM\nJreO2KC/l8MzQsa8QeC8IVMx2VmJ0ucVWR6QiPECgYAMtCRhuVASkzGSRZde2HO2\nk9UTvO6xl70hNnrRxQagcY0u/rzOHnIGBB7PVlypyO+QeZmdGtnROcFrmZbYfRJj\nDNYQ9WJz7a6TjUM7lDMcAk3zpmsR0gnFmq2oBqgqpCKoZqgeiYG9eO+y4f1IZlGZ\n/FdycvEiYyCMZY7htHkg4A==\n-----END PRIVATE KEY-----";
const cert = "-----BEGIN CERTIFICATE-----\nMIIC+zCCAeOgAwIBAgIUJsRKFASK+UextaiqhoAX2j2mKi0wDQYJKoZIhvcNAQEL\nBQAwFDESMBAGA1UEAwwJMTI3LjAuMC4xMCAXDTI2MTIyMjA2NTk1MVoYDzIxMjYx\nMTI4MDY1OTUxWjAUMRIwEAYDVQQDDAkxMjcuMC4wLjEwggEiMA0GCSqGSIb3DQEB\nAQUAA4IBDwAwggEKAoIBAQC9MYiofwJG7GokAk3HZ5gOgg33a81y1MBBvTksRgik\n1V8vVINykF1UIRogLxu8rJ2TFA5hEV7TqoPw7vbnOY7eWUUtlTqALWRf7Kk4kvWZ\n+5JVDmgE3ViZuXX5UJDAJXm4NrYrPgu/OeuRfMzrNppIuoJvemPiICXRawFvMpne\n6TccyPOsMioPK+ZsF+AlD6KIptBYxF68tST4sjt8gHJwrorzgMSNVFSoi5qW1Q6K\nqxHF4e5v9ZYCBx0u2ESCJ8OCfQM2GXx6Vc4RajlbVxwt8S3+yE5tyaKj5gA6TpPR\nlHCxQlQhUQAmI3SpRThXRZXkKCf/A75LlGwa5mTCa/LlAgMBAAGjQzBBMB0GA1Ud\nDgQWBBRO9O4GCD5I+r+wMzpPoGlKpcJL6DAPBgNVHRMBAf8EBTADAQH/MA8GA1Ud\nEQQIMAaHBH8AAAEwDQYJKoZIhvcNAQELBQADggEBAKHfzjNCKuPgKq8zNFO9BDmd\njvjGs9mJHzHjwz8zTPZ1qBKjl2iQTTLnh49QK5WFJCYpNlaZOxKP26L+s2Swhtfl\nvdY7mh3V9rkC+HQ0cTwidBA7QMiWrVB9f/q2isA4GwF7+64v/SGia1MK1R/BS10q\n8ZLCIbvAJ3IcQZj3rIhezmjCPqwe+vd01mMQQGNqwdWNfCzitisZI5G2BnzxCWFu\nt5oRwppGHTBe/Ld3IQBV7aLjvXHZrlind3VqOT2obpbq5pu1c7PTbrLfvLCp0tl1\nSplYXarMhgFGdNxMohUve+pblTV2jmOeuM7udHSHKnKp3tfwj2G33IupkWWzlDQ=\n-----END CERTIFICATE-----";

const server = tls.createServer({ key, cert, minVersion: 'TLSv1.3' }, (sock) => {
  sock.on('data', (d) => sock.write(d));
  sock.on('error', () => {});
});
server.listen(0, '127.0.0.1', () => {
  const { port } = server.address();
  const sock = tls.connect({ host: '127.0.0.1', port, ca: [cert] }, () => {
    assert(sock.authorized, 'certificate verified');
    sock.write('ping');
  });
  sock.on('data', (d) => {
    try {
      assert.strictEqual(d.toString(), 'ping');
      const protocol = sock.getProtocol();
      sock.end();
      server.close();
      console.log(`crypto: ok (sha256, random, pbkdf2, tls ${protocol})`);
    } catch (err) {
      console.error(err);
      process.exitCode = 1;
    }
  });
  sock.on('error', (err) => { console.error(err); process.exitCode = 1; });
});
