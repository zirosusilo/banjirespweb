import { existsSync } from 'node:fs';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { randomBytes } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const root = fileURLToPath(new URL('../', import.meta.url));
const envPath = path.join(root, '.env');
let text;
if (!existsSync(envPath)) {
  text = [
    '# Konfigurasi privat SIAGA-LoRa. Jangan dibagikan kepada penonton.',
    'HOST=0.0.0.0', 'PORT=3000',
    `API_KEY=${randomBytes(32).toString('hex')}`,
    `SIGNING_KEY=${randomBytes(32).toString('hex')}`,
    `WIFI_PASSWORD=${randomBytes(18).toString('base64url')}`,
    'STALE_MS=2000', 'SENSOR_HEIGHT_CM=', 'LOG_RETENTION_DAYS=30', 'MAX_VIEWERS=32', ''
  ].join('\n');
  await writeFile(envPath, text, { flag: 'wx', mode: 0o600 });
  console.log('.env dibuat dengan kunci dan sandi Wi-Fi acak.');
} else text = await readFile(envPath, 'utf8');
const read = key => new RegExp(`^${key}=([^\r\n]*)`, 'm').exec(text)?.[1].trim().replace(/^['"]|['"]$/g, '');
const apiKey = read('API_KEY');
const signingKey = read('SIGNING_KEY');
const wifi = read('WIFI_PASSWORD');
if (!/^[a-zA-Z0-9_-]{32,128}$/.test(apiKey || '') || apiKey.startsWith('GANTI_') ||
    !/^[a-zA-Z0-9_-]{32,128}$/.test(signingKey || '') || signingKey.startsWith('GANTI_') || apiKey === signingKey ||
    !/^[a-zA-Z0-9_-]{12,63}$/.test(wifi || '') || wifi.startsWith('GANTI_')) {
  throw new Error('Konfigurasi rahasia belum valid. Isi API_KEY, SIGNING_KEY, dan WIFI_PASSWORD di .env.');
}
const firmwareDir = path.join(root, 'firmware', 'siaga_lora_rx');
await mkdir(firmwareDir, { recursive: true });
const secrets = `// Dibuat otomatis dari .env oleh scripts/setup.js. Jangan dibagikan.\n#pragma once\n#define SIAGA_WIFI_PASSWORD "${wifi}"\n#define SIAGA_API_KEY "${apiKey}"\n#define SIAGA_SIGNING_KEY "${signingKey}"\n#define SIAGA_SERVER_PORT ${read('PORT') || '3000'}\n`;
const secretsPath = path.join(firmwareDir, 'secrets.h');
if (!existsSync(secretsPath) || await readFile(secretsPath, 'utf8') !== secrets) {
  await writeFile(secretsPath, secrets, { mode: 0o600 });
  console.log('firmware/siaga_lora_rx/secrets.h disinkronkan. Unggah ulang firmware jika kunci berubah.');
}
console.log(`Konfigurasi siap. Wi-Fi SIAGA-LoRa-AP · sandi: ${wifi}`);
console.log('Jaga konsol startup agar tidak terlihat oleh tamu; rahasia ini tidak ditulis ke log server.');
