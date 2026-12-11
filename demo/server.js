import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomBytes } from 'node:crypto';
import { networkInterfaces } from 'node:os';
import express from 'express';
import { createApplication } from '../server/app.js';
import { constantEqual, limiter } from '../server/security.js';

const root = fileURLToPath(new URL('../', import.meta.url));
const token = randomBytes(32).toString('hex');
// Server utama tidak memasang router ini.
const router = express.Router();
const loopbackOnly = (req, res, next) => {
  if (!['127.0.0.1', '::1', '::ffff:127.0.0.1'].includes(req.socket.remoteAddress)) return res.status(403).end();
  next();
};
let scenario = 'auto';
let sequence = 0;
let phase = 0;
router.get('/api/demo/session', loopbackOnly, (req, res) => res.json({ token }));
router.post('/api/demo/scenario', loopbackOnly, limiter({ limit: 30, windowMs: 60000 }),
  (req, res, next) => constantEqual(req.get('X-Demo-Token'), token) ? next() : res.status(401).end(),
  express.json({ limit: 256, inflate: false }), (req, res) => {
    const requested = req.body?.scenario;
    if (!['auto', 'AMAN', 'WASPADA', 'BAHAYA', 'GANGGUAN', 'pause'].includes(requested)) return res.status(400).end();
    scenario = requested; phase = 0;
    res.json({ scenario });
  });
const service = await createApplication({
  host: '0.0.0.0', port: Number(process.env.DEMO_PORT || 3001),
  apiKey: randomBytes(32).toString('hex'), signingKey: randomBytes(32).toString('hex'),
  staleMs: 2000, sensorHeight: 150, retentionDays: 7, maxViewers: 32,
  storageDir: path.join(root, 'demo', 'storage'), publicDir: path.join(root, 'public'), demo: true
}, app => app.use(router));
let active = false;
async function generate() {
  if (active || scenario === 'pause') return;
  active = true;
  try {
    const stages = ['AMAN', 'WASPADA', 'BAHAYA', 'GANGGUAN'];
    const status = scenario === 'auto' ? stages[Math.floor(phase++ / 15) % stages.length] : scenario;
    const base = { AMAN: 117, WASPADA: 67, BAHAYA: 27, GANGGUAN: -1 }[status];
    await service.ingest({
      gps: 'FIX', lat: '-6.200000', lon: '106.816666',
      dist: base < 0 ? -1 : Math.round((base + Math.sin(sequence / 4) * 4) * 10) / 10,
      status, pump: status === 'BAHAYA' || status === 'WASPADA' ? 'ON' : 'OFF',
      seq: ++sequence, rssi: -72
    });
  } catch (error) { console.error('Demo gagal menyimpan:', error.message); }
  finally { active = false; }
}
await service.listen();
const port = process.env.DEMO_PORT || 3001;
const addresses = Object.values(networkInterfaces()).flat()
  .filter(item => item && item.family === 'IPv4' && !item.internal)
  .map(item => item.address);
console.log(`DEMO SIAGA-LoRa: http://localhost:${port}`);
if (addresses.length) console.log(`Demo di Wi-Fi/hotspot: ${addresses.map(address => `http://${address}:${port}`).join('  ')}`);
console.log('DATA SIMULASI. Tidak menggunakan API key atau log perangkat asli.');
const timer = setInterval(generate, 1000);
await generate();
for (const signal of ['SIGINT', 'SIGTERM']) process.once(signal, async () => {
  clearInterval(timer); await service.close(); process.exit(0);
});
