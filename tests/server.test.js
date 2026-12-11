import test from 'node:test';
import assert from 'node:assert/strict';
import { createHmac, randomBytes } from 'node:crypto';
import { createSocket } from 'node:dgram';
import { mkdtemp, rm, readFile, readdir } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createApplication } from '../server/app.js';
import { LogStore } from '../server/storage.js';

const sample = sequence => ({ gps: 'FIX', lat: '-6.200000', lon: '106.816666', dist: 12.5,
  status: 'AMAN', pump: 'OFF', seq: sequence, rssi: -72 });

async function fixture(t) {
  const directory = await mkdtemp(path.join(tmpdir(), 'siaga-test-'));
  const config = {
    host: '127.0.0.1', port: 0,
    apiKey: randomBytes(32).toString('hex'), signingKey: randomBytes(32).toString('hex'),
    staleMs: 2000, sensorHeight: null, retentionDays: 30, maxViewers: 2,
    storageDir: path.join(directory, 'storage'), publicDir: fileURLToPath(new URL('../public/', import.meta.url)),
    demo: false
  };
  const service = await createApplication(config);
  await service.listen();
  const port = service.server.address().port;
  t.after(async () => { await service.close(); await rm(directory, { recursive: true, force: true }); });
  return { service, config, url: `http://127.0.0.1:${port}` };
}

function signature(key, nonce, boot, counter, body) {
  return createHmac('sha256', key).update(`${nonce}\n${boot}\n${counter}\n`).update(body).digest('hex');
}

test('validasi menolak enum dan properti tambahan walaupun tanda tangan benar', async t => {
  const { config, url } = await fixture(t);
  const auth = { 'X-API-Key': config.apiKey };
  const nonce = await (await fetch(`${url}/api/session`, { headers: auth })).text();
  const boot = '1234567890abcdef';
  const send = async (body, counter) => fetch(`${url}/api/sensor`, { method: 'POST', headers: {
    ...auth, 'Content-Type': 'application/json', 'X-Server-Nonce': nonce,
    'X-Device-Boot': boot, 'X-Counter': String(counter),
    'X-Signature': signature(config.signingKey, nonce, boot, String(counter), body)
  }, body });
  let response = await send(JSON.stringify({ ...sample(1), status: 'SIREN' }), 1);
  assert.equal(response.status, 400);
  response = await send(JSON.stringify({ ...sample(2), injected: '<script>' }), 2);
  assert.equal(response.status, 400);
});

test('API menerima satu tanda tangan segar, menolak replay, dan memulihkan riwayat dari JSONL', async t => {
  const { service, config, url } = await fixture(t);
  const auth = { 'X-API-Key': config.apiKey };
  const nonceResponse = await fetch(`${url}/api/session`, { headers: auth });
  assert.equal(nonceResponse.status, 200);
  const nonce = await nonceResponse.text();
  assert.match(nonce, /^[a-f0-9]{32}$/);
  const payload = JSON.stringify(sample(7));
  const headers = {
    ...auth, 'Content-Type': 'application/json', 'X-Server-Nonce': nonce,
    'X-Device-Boot': '1234567890abcdef', 'X-Counter': '1',
    'X-Signature': signature(config.signingKey, nonce, '1234567890abcdef', '1', payload)
  };
  let response = await fetch(`${url}/api/sensor`, { method: 'POST', headers, body: payload });
  assert.equal(response.status, 204);
  response = await fetch(`${url}/api/sensor`, { method: 'POST', headers, body: payload });
  assert.equal(response.status, 409);
  assert.equal(service.store.history.length, 1);

  const log = (await service.store.list())[0];
  assert.equal(log.name, `${new Date().toISOString().slice(0, 10)}-000.jsonl`);
  assert.match(await readFile(path.join(config.storageDir, log.name), 'utf8'), /"seq":7/);
  await service.close();
  const recovered = new LogStore(config.storageDir, 30);
  await recovered.init();
  assert.equal(recovered.latest.seq, 7);
  assert.equal(recovered.history.length, 1);
  assert.deepEqual(await readdir(config.storageDir), [log.name]);
});

test('API key, media type, and unreadable log paths fail closed', async t => {
  const { config, url } = await fixture(t);
  let response = await fetch(`${url}/api/session`);
  assert.equal(response.status, 401);
  response = await fetch(`${url}/api/sensor`, { method: 'POST', headers: {
    'X-API-Key': config.apiKey, 'Content-Type': 'text/plain'
  }, body: '{}' });
  assert.equal(response.status, 415);
  response = await fetch(`${url}/api/logs/..%5C..%5C.env?format=csv`);
  assert.ok([400, 404].includes(response.status));
});

test('layanan membatasi Origin dan tidak menyediakan endpoint tulis log kepada pengunjung', async t => {
  const { url } = await fixture(t);
  const blocked = await fetch(`${url}/api/latest`, { headers: { Origin: 'http://example.com' } });
  assert.equal(blocked.status, 403);
  const write = await fetch(`${url}/api/logs/anything`, { method: 'POST' });
  assert.equal(write.status, 404);
});

test('dashboard statis dan SSE mengirim pembacaan ke beberapa penonton secara langsung', async t => {
  const { service, url } = await fixture(t);
  const first = await fetch(`${url}/`);
  assert.equal(first.status, 200);
  assert.match(first.headers.get('content-security-policy'), /default-src 'self'/);
  assert.equal(first.headers.get('x-powered-by'), null);
  assert.match(await first.text(), /lang="id"/);

  const open = () => fetch(`${url}/api/events`, { signal: AbortSignal.timeout(5000) });
  const viewer1 = await open();
  const viewer2 = await open();
  assert.match(viewer1.headers.get('content-type'), /^text\/event-stream(?:;|$)/);
  const overLimit = await open();
  assert.equal(overLimit.status, 429);

  const reader = viewer1.body.getReader();
  const decoder = new TextDecoder();
  let received = '';
  const firstRead = await reader.read();
  received += decoder.decode(firstRead.value);
  assert.match(received, /event: snapshot/);
  await service.ingest(sample(42));
  const deadline = Date.now() + 3000;
  while (!received.includes('event: sensor') && Date.now() < deadline) {
    const next = await reader.read();
    received += decoder.decode(next.value);
  }
  assert.match(received, /"seq":42/);
  const latest = await fetch(`${url}/api/latest`).then(response => response.json());
  const history = await fetch(`${url}/api/history`).then(response => response.json());
  assert.equal(latest.latest.seq, 42);
  assert.equal(history.at(-1).seq, 42);
  await reader.cancel();
  await viewer2.body.cancel();
});

test('deteksi server UDP menjawab permintaan dengan API key yang benar', async t => {
  const directory = await mkdtemp(path.join(tmpdir(), 'siaga-discovery-'));
  const probe = createSocket('udp4');
  await new Promise((resolve, reject) => {
    probe.once('error', reject);
    probe.bind(0, '127.0.0.1', resolve);
  });
  const discoveryPort = probe.address().port;
  await new Promise(resolve => probe.close(resolve));
  const config = {
    host: '127.0.0.1', port: 0, discoveryPort,
    apiKey: randomBytes(32).toString('hex'), signingKey: randomBytes(32).toString('hex'),
    staleMs: 2000, sensorHeight: null, retentionDays: 30, maxViewers: 2,
    storageDir: path.join(directory, 'storage'), publicDir: fileURLToPath(new URL('../public/', import.meta.url)),
    demo: false
  };
  const service = await createApplication(config);
  await service.listen();
  t.after(async () => { await service.close(); await rm(directory, { recursive: true, force: true }); });
  const client = createSocket('udp4');
  const reply = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('deteksi UDP tidak menjawab')), 3000);
    client.once('message', message => {
      clearTimeout(timer);
      resolve(message.toString('utf8'));
    });
    client.send(`SIAGA-DISCOVER:${config.apiKey}`, discoveryPort, '127.0.0.1');
  });
  client.close();
  assert.equal(reply, 'SIAGA-SERVER');
});
