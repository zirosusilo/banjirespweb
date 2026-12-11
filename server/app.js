import express from 'express';
import { createServer } from 'node:http';
import { randomBytes } from 'node:crypto';
import { once } from 'node:events';
import { stat } from 'node:fs/promises';
import { LogStore } from './storage.js';
import { validateSensor } from './validation.js';
import { createSensorAuth, limiter } from './security.js';
import { createDiscovery } from './discovery.js';

export async function createApplication(config, extend = () => {}) {
  const store = new LogStore(config.storageDir, config.retentionDays);
  await store.init();
  const discovery = createDiscovery(config);
  try {
    await discovery.listen();
  } catch (error) {
    console.error('Deteksi server UDP tidak aktif:', error.message);
  }
  const app = express();
  app.disable('x-powered-by');
  app.set('trust proxy', false);
  const viewers = new Set();
  const auth = createSensorAuth(config);
  let storageHealthy = true;
  let lastLiveAt = store.latest ? Date.parse(store.latest.receivedAt) : 0;
  let lastConnection = 'waiting';
  let closed = false;
  const serverId = randomBytes(8).toString('hex');
  const connection = () => !store.latest ? 'waiting' : !lastLiveAt || Date.now() - lastLiveAt > config.staleMs ? 'stale' : 'live';
  const info = () => ({
    serverTime: Date.now(), serverId, connection: connection(), lastLiveAt,
    storageHealthy, demo: config.demo, staleMs: config.staleMs,
    sensorHeight: config.sensorHeight, retentionDays: config.retentionDays
  });
  const snapshot = () => ({ ...info(), latest: store.latest, history: store.history });
  function send(res, event, data) {
    if (res.destroyed || res.writableEnded) return false;
    // Jangan biarkan penonton lambat menimbun data di RAM.
    if (res.writableLength > 16384) { res.destroy(); return false; }
    return res.write(`event: ${event}\ndata: ${JSON.stringify(data)}\n\n`);
  }
  function broadcast(event, data) {
    for (const viewer of viewers) send(viewer.res, event, data);
  }

  app.use((req, res, next) => {
    res.set({
      'Content-Security-Policy': "default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; media-src 'self' blob:; font-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
      'X-Content-Type-Options': 'nosniff',
      'Referrer-Policy': 'no-referrer',
      'X-Frame-Options': 'DENY',
      'Permissions-Policy': 'camera=(), microphone=(), geolocation=()',
      'Cache-Control': 'no-store'
    });
    // Browser lintas situs tidak boleh mengirim atau membaca API lokal.
    if (req.get('Sec-Fetch-Site') === 'cross-site') return res.status(403).end();
    const origin = req.get('Origin');
    if (origin && origin !== `http://${req.get('Host')}`) return res.status(403).end();
    // Tolak Host eksternal untuk mengurangi akses melalui DNS rebinding.
    const host = (req.get('Host') || '').toLowerCase();
    if (!/^(?:localhost|127\.0\.0\.1|192\.168\.\d{1,3}\.\d{1,3}|10\.\d{1,3}\.\d{1,3}\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}|\[::1\])(?::\d{1,5})?$/.test(host)) {
      return res.status(403).end();
    }
    next();
  });
  app.use(limiter({ limit: 600, windowMs: 60000 }));
  app.use('/api', (req, res, next) => { res.set('Cache-Control', 'no-store'); next(); });

  const sensorLimit = limiter({ limit: 4, windowMs: 1000 });
  const parseJson = express.json({
    limit: 1024, strict: true, inflate: false,
    verify(req, res, buffer) { req.rawBody = buffer; }
  });
  app.get('/api/session', sensorLimit, auth.apiKey, (req, res) => {
    res.type('text/plain').send(auth.nonce);
  });

  async function ingest(payload) {
    const error = validateSensor(payload);
    if (error) throw Object.assign(new Error(error), { status: 400 });
    const record = { ...payload, receivedAt: new Date().toISOString(), id: randomBytes(8).toString('hex') };
    try {
      await store.append(record);
      storageHealthy = true;
    } catch (error) {
      storageHealthy = false;
      broadcast('health', info());
      throw error;
    }
    lastLiveAt = Date.now();
    lastConnection = 'live';
    broadcast('sensor', { record, ...info() });
    return record;
  }

  app.post('/api/sensor', sensorLimit, auth.apiKey, (req, res, next) => {
    if (!req.is('application/json')) return res.status(415).json({ error: 'Gunakan application/json.' });
    next();
  }, parseJson, (req, res, next) => {
    if (!req.rawBody) return res.status(400).json({ error: 'Payload kosong.' });
    next();
  }, (req, res, next) => {
    // Validasi sebelum menaikkan counter mencegah payload rusak menghabiskan sesi sensor.
    const error = validateSensor(req.body);
    if (error) return res.status(400).json({ error });
    next();
  }, auth.signature, async (req, res) => {
    await ingest(req.body);
    res.status(204).end();
  });
  app.get('/api/latest', (req, res) => res.json({ ...info(), latest: store.latest }));
  app.get('/api/history', (req, res) => res.json(store.history));
  app.get('/api/config', (req, res) => res.json(info()));
  app.get('/api/events', (req, res) => {
    const ip = req.socket.remoteAddress;
    if (viewers.size >= config.maxViewers || [...viewers].filter(v => v.ip === ip).length >= 4) {
      return res.status(429).json({ error: 'Batas penonton tercapai.' });
    }
    res.status(200).set({ 'Content-Type': 'text/event-stream', 'Connection': 'keep-alive', 'X-Accel-Buffering': 'no' });
    res.flushHeaders();
    req.socket.setTimeout(0);
    res.write('retry: 2000\n\n');
    const viewer = { res, ip };
    viewers.add(viewer);
    send(res, 'snapshot', snapshot());
    res.on('close', () => viewers.delete(viewer));
  });

  const exportLimit = limiter({ limit: 12, windowMs: 60000 });
  const exports = new Set();
  app.get('/api/logs', exportLimit, async (req, res) => res.json(await store.list()));
  app.get('/api/logs/:name', exportLimit, async (req, res) => {
    const name = req.params.name;
    let filename;
    try { filename = store.resolve(name); } catch { return res.status(400).json({ error: 'Nama log tidak valid.' }); }
    await stat(filename);
    if (req.query.format !== 'csv') {
      return res.download(filename, name, error => { if (error && !res.headersSent) res.status(404).end(); });
    }
    if (exports.has(req.socket.remoteAddress) || exports.size >= 4) return res.status(429).end();
    const ip = req.socket.remoteAddress;
    exports.add(ip);
    res.type('text/csv').attachment(name.replace('.jsonl', '.csv'));
    const header = ['receivedAt', 'status', 'dist', 'pump', 'gps', 'lat', 'lon', 'seq', 'rssi'];
    const cell = value => `"${String(value ?? '').replace(/^[=+@\t\r]/, "'").replaceAll('"', '""')}"`;
    const write = async text => {
      if (res.destroyed) return false;
      if (!res.write(text)) await once(res, 'drain', { signal: AbortSignal.timeout(10000) });
      return !res.destroyed;
    };
    try {
      await write('\ufeff' + header.join(',') + '\r\n');
      for await (const record of store.records(name)) {
        if (!await write(header.map(key => cell(record[key])).join(',') + '\r\n')) break;
      }
      res.end();
    } finally { exports.delete(ip); }
  });
  extend(app);
  app.use(express.static(config.publicDir, { dotfiles: 'deny', index: 'index.html', etag: true, maxAge: 0 }));
  app.use((req, res) => res.status(404).json({ error: 'Halaman tidak ditemukan.' }));
  app.use((error, req, res, next) => {
    if (res.headersSent) { res.destroy(); return; }
    const status = error.status || (error.code === 'ENOENT' ? 404 : 500);
    if (status >= 500) console.error('Permintaan gagal:', error.code || error.message);
    const message = status === 413 ? 'Payload terlalu besar.' : status === 400 ? 'Data tidak valid.' :
      status === 404 ? 'Berkas tidak ditemukan.' : status === 415 ? 'Format data tidak didukung.' :
      status >= 500 ? 'Server tidak dapat memproses data. Periksa penyimpanan laptop.' : 'Permintaan ditolak.';
    res.status(status).json({ error: message });
  });
  const server = createServer({ maxHeaderSize: 8192, headersTimeout: 5000, requestTimeout: 5000 }, app);
  server.maxConnections = 128;
  server.keepAliveTimeout = 5000;
  server.setTimeout(15000);
  const heartbeat = setInterval(() => {
    const next = connection();
    if (next !== lastConnection) {
      lastConnection = next;
      broadcast('health', info());
    }
    broadcast('heartbeat', info());
  }, 1000);
  heartbeat.unref();
  const cleanup = setInterval(() => store.prune().catch(() => { storageHealthy = false; }), 3600000);
  cleanup.unref();

  return {
    app, server, store, ingest, info,
    listen: () => new Promise((resolve, reject) => {
      server.once('error', reject);
      server.listen(config.port, config.host, () => { server.removeListener('error', reject); resolve(server.address()); });
    }),
    async close() {
      if (closed) return;
      closed = true;
      clearInterval(heartbeat);
      clearInterval(cleanup);
      for (const viewer of viewers) viewer.res.end();
      if (server.listening) await new Promise(resolve => server.close(resolve));
      await discovery.close();
      await store.queue;
    }
  };
}
