import { networkInterfaces } from 'node:os';
import { readConfig } from './config.js';
import { createApplication } from './app.js';

function lanAddresses() {
  return Object.values(networkInterfaces()).flat()
    .filter(item => item && item.family === 'IPv4' && !item.internal)
    .map(item => item.address);
}

try {
  const config = readConfig();
  const service = await createApplication(config);
  await service.listen();
  const addresses = lanAddresses();
  console.log(`SIAGA-LoRa aktif: http://localhost:${config.port}`);
  console.log(addresses.length
    ? `Alamat di Wi-Fi/hotspot: ${addresses.map(address => `http://${address}:${config.port}`).join('  ')}`
    : 'Alamat Wi-Fi/hotspot belum tersedia. Sambungkan laptop ke Wi-Fi lalu jalankan ulang.');
  console.log('ESP8266 tidak perlu IP tetap: server ditemukan otomatis lewat UDP.');
  console.log('Jika SERVER_HOST diisi di .env, gunakan salah satu alamat di atas.');
  console.log(`Log disimpan ${config.retentionDays} hari. Hentikan dengan Ctrl+C.`);
  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.once(signal, async () => { await service.close(); process.exit(0); });
  }
} catch (error) {
  console.error('Tidak dapat memulai SIAGA-LoRa:', error.message);
  process.exitCode = 1;
}
