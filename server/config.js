import { existsSync } from 'node:fs';
import { loadEnvFile } from 'node:process';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

export const ROOT = fileURLToPath(new URL('../', import.meta.url));

export function readConfig() {
  const envPath = path.join(ROOT, '.env');
  if (existsSync(envPath)) loadEnvFile(envPath);
  const integer = (name, fallback, min, max) => {
    const value = Number(process.env[name] ?? fallback);
    if (!Number.isInteger(value) || value < min || value > max) {
      throw new Error(`${name} harus bilangan bulat ${min}–${max}.`);
    }
    return value;
  };
  for (const name of ['API_KEY', 'SIGNING_KEY']) {
    const key = process.env[name] || '';
    if (!/^[a-zA-Z0-9_-]{32,128}$/.test(key) || key.startsWith('GANTI_')) {
      throw new Error(`${name} belum aman. Jalankan mulai.bat atau npm run setup.`);
    }
  }
  if (process.env.API_KEY === process.env.SIGNING_KEY) {
    throw new Error('API_KEY dan SIGNING_KEY harus berbeda.');
  }
  const rawHeight = process.env.SENSOR_HEIGHT_CM;
  const sensorHeight = rawHeight ? Number(rawHeight) : null;
  if (sensorHeight !== null && (!Number.isFinite(sensorHeight) || sensorHeight <= 0 || sensorHeight > 100000)) {
    throw new Error('SENSOR_HEIGHT_CM harus kosong atau angka positif maksimal 100000.');
  }
  const port = integer('PORT', 3000, 1, 65535);
  return {
    host: process.env.HOST || '0.0.0.0',
    port,
    discoveryPort: port,
    apiKey: process.env.API_KEY,
    signingKey: process.env.SIGNING_KEY,
    staleMs: integer('STALE_MS', 10000, 1000, 300000),
    sensorHeight,
    retentionDays: integer('LOG_RETENTION_DAYS', 30, 1, 365),
    maxViewers: integer('MAX_VIEWERS', 32, 1, 128),
    storageDir: path.join(ROOT, 'server', 'storage'),
    publicDir: path.join(ROOT, 'public'),
    demo: false
  };
}
