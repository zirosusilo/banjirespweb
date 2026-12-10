import { readConfig } from './config.js';
import { createApplication } from './app.js';

try {
  const config = readConfig();
  const service = await createApplication(config);
  await service.listen();
  console.log(`SIAGA-LoRa aktif: http://localhost:${config.port}`);
  console.log(`Alamat untuk HP: http://192.168.4.2:${config.port}`);
  console.log(`Log disimpan ${config.retentionDays} hari. Hentikan dengan Ctrl+C.`);
  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.once(signal, async () => { await service.close(); process.exit(0); });
  }
} catch (error) {
  console.error('Tidak dapat memulai SIAGA-LoRa:', error.message);
  process.exitCode = 1;
}
