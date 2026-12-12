import { existsSync } from 'node:fs';
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import { randomBytes } from 'node:crypto';
import { fileURLToPath } from 'node:url';
import { parseEnv } from 'node:util';
import { createInterface } from 'node:readline/promises';
import { isIPv4 } from 'node:net';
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
    'WIFI_SSID=',
    'WIFI_PASSWORD=',
    'SERVER_HOST=',
    'STALE_MS=10000', 'SENSOR_HEIGHT_CM=', 'LOG_RETENTION_DAYS=30', 'MAX_VIEWERS=32', ''
  ].join('\n');
  await writeFile(envPath, text, { flag: 'wx', mode: 0o600 });
  console.log('.env dibuat dengan kunci acak. Isi Wi-Fi/hotspot yang dipakai bersama.');
} else text = await readFile(envPath, 'utf8');

const env = parseEnv(text.replace(/^\uFEFF/, ''));
for (const name of ['API_KEY', 'SIGNING_KEY']) {
  const value = env[name] || '';
  if (!/^[a-zA-Z0-9_-]{32,128}$/.test(value) || value.startsWith('GANTI_')) {
    throw new Error(`${name} harus berisi 32–128 karakter huruf, angka, tanda hubung, atau garis bawah; gunakan kunci acak, bukan nilai contoh.`);
  }
}
const apiKey = env.API_KEY;
const signingKey = env.SIGNING_KEY;
if (apiKey === signingKey) {
  throw new Error('API_KEY dan SIGNING_KEY harus berbeda.');
}

const envQuote = value => {
  if (!value.includes("'")) return `'${value}'`;
  if (!value.includes('"') && !value.includes('\\n') && !value.includes('\\r')) return `"${value}"`;
  throw new Error('Nilai Wi-Fi tidak dapat ditulis otomatis karena memuat kutip tunggal dan ganda. Edit .env secara manual.');
};
const setValue = (current, key, value) => {
  const line = `${key}=${envQuote(value)}`;
  const pattern = new RegExp(`^[\\t ]*${key}[\\t ]*=.*$`, 'm');
  if (pattern.test(current)) return current.replace(pattern, line);
  return current.replace(/\r?\n?$/, '') + '\n' + line + '\n';
};
const placeholder = value => !value || value.startsWith('GANTI_');
let changed = false;
const needSsid = placeholder(env.WIFI_SSID);
const needPassword = needSsid || placeholder(env.WIFI_PASSWORD);

if (needSsid || needPassword) {
  if (!process.stdin.isTTY || !process.stdout.isTTY) {
    if (needSsid) throw new Error('WIFI_SSID belum diisi. Isi nama Wi-Fi/hotspot yang sama untuk laptop dan ESP8266 di .env.');
    throw new Error('WIFI_PASSWORD belum diisi. Gunakan sandi Wi-Fi/hotspot 8–63 karakter ASCII di .env.');
  }
  const readline = createInterface({ input: process.stdin, output: process.stdout });
  try {
    console.log('Masukkan Wi-Fi atau hotspot yang sama untuk laptop server dan ESP8266.');
    if (needSsid) {
      let ssid = '';
      while (!ssid || ssid.length > 32 || /[\x00-\x1F\x7F]/.test(ssid)) {
        ssid = (await readline.question('Nama Wi-Fi/hotspot (SSID) yang dipakai laptop dan ESP: ')).trim();
        if (!ssid || ssid.length > 32) console.log('SSID harus 1–32 karakter tanpa baris baru.');
      }
      env.WIFI_SSID = ssid;
      text = setValue(text, 'WIFI_SSID', ssid);
      changed = true;
    }
    if (needPassword) {
      let password = '';
      while (password.length < 8 || password.length > 63 || !/^[\x20-\x7E]+$/.test(password)) {
        password = await readline.question('Sandi Wi-Fi/hotspot (8–63 karakter ASCII): ');
        if (password.length < 8 || password.length > 63 || !/^[\x20-\x7E]+$/.test(password)) {
          console.log('Sandi harus 8–63 karakter ASCII yang dapat dicetak.');
        }
      }
      env.WIFI_PASSWORD = password;
      text = setValue(text, 'WIFI_PASSWORD', password);
      changed = true;
    }
    if (needSsid) {
      const answer = (await readline.question('Alamat IPv4 laptop di Wi-Fi itu (kosongkan untuk deteksi otomatis): ')).trim();
      if (answer && !isIPv4(answer)) throw new Error('Alamat server harus IPv4 yang valid, misalnya 192.168.1.10.');
      env.SERVER_HOST = answer;
      text = setValue(text, 'SERVER_HOST', answer);
      changed = true;
    }
  } finally {
    readline.close();
  }
}

const wifi = env.WIFI_PASSWORD || '';
if (wifi.length < 8 || wifi.length > 63) {
  throw new Error('WIFI_PASSWORD harus terdiri dari 8–63 karakter. Gunakan sandi Wi-Fi/hotspot yang sama dengan laptop.');
}
if (!/^[\x20-\x7E]+$/.test(wifi)) {
  throw new Error('WIFI_PASSWORD hanya boleh berisi karakter ASCII yang dapat dicetak: huruf, angka, spasi, dan simbol; tanpa tab atau baris baru.');
}
const ssid = env.WIFI_SSID || '';
if (!ssid || ssid.length > 32 || /[\x00-\x1F\x7F]/.test(ssid)) {
  throw new Error('WIFI_SSID harus 1–32 karakter tanpa baris baru. Gunakan nama Wi-Fi/hotspot yang sama dengan laptop.');
}
const serverHost = (env.SERVER_HOST || '').trim();
if (serverHost && !isIPv4(serverHost)) {
  throw new Error('SERVER_HOST harus kosong atau alamat IPv4 laptop, misalnya 192.168.1.10.');
}
const port = Number(env.PORT || 3000);
if (!Number.isInteger(port) || port < 1 || port > 65535) {
  throw new Error('PORT harus bilangan bulat 1–65535.');
}
if (changed) await writeFile(envPath, text, { mode: 0o600 });

const firmwareDir = path.join(root, 'firmware', 'siaga_lora_rx');
await mkdir(firmwareDir, { recursive: true });
const cppString = value => `"${value.replace(/[\\"?]/g, character => `\\${character}`)}"`;
const secrets = `// Dibuat otomatis dari .env oleh scripts/setup.js. Jangan dibagikan.\n#pragma once\n#define SIAGA_WIFI_SSID ${cppString(ssid)}\n#define SIAGA_WIFI_PASSWORD ${cppString(wifi)}\n#define SIAGA_SERVER_HOST ${cppString(serverHost)}\n#define SIAGA_API_KEY ${cppString(apiKey)}\n#define SIAGA_SIGNING_KEY ${cppString(signingKey)}\n#define SIAGA_SERVER_PORT ${port}\n`;
const secretsPath = path.join(firmwareDir, 'secrets.h');
if (!existsSync(secretsPath) || await readFile(secretsPath, 'utf8') !== secrets) {
  await writeFile(secretsPath, secrets, { mode: 0o600 });
  console.log('firmware/siaga_lora_rx/secrets.h disinkronkan. Unggah ulang firmware jika Wi-Fi atau kunci berubah.');
}
console.log(`Konfigurasi siap. Wi-Fi: ${ssid}${serverHost ? ` · server tetap ${serverHost}` : ' · server ditemukan otomatis'}`);
if (Number(env.STALE_MS || 10000) < 7000) {
  console.log('Receiver mengirim tiap 3 detik. Setel STALE_MS=10000 di .env agar dashboard tidak menandai jeda normal sebagai data terhenti.');
}
console.log('Jaga konsol startup agar tidak terlihat oleh tamu; rahasia ini tidak ditulis ke log server.');
