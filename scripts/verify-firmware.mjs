import assert from 'node:assert/strict';
import { createHash, createHmac } from 'node:crypto';
import { execFile } from 'node:child_process';
import { cp, mkdir, mkdtemp, readFile, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { createApplication } from '../server/app.js';

const run = promisify(execFile);
const root = fileURLToPath(new URL('../', import.meta.url));
const [core, baseline, compiler = 'g++', outputDirectory] = process.argv.slice(2);
if (!core || !baseline) {
  throw new Error('Usage: node scripts/verify-firmware.mjs <ESP8266 core 3.1.2 directory> <baseline sketch directory> [g++ executable] [output directory]');
}
const output = outputDirectory || await mkdtemp(path.join(tmpdir(), 'siaga-firmware-check-'));
await mkdir(output, { recursive: true });
const sketch = path.join(output, 'sketch');
await cp(path.join(root, 'firmware', 'siaga_lora_rx'), sketch, {
  recursive: true, filter: filename => path.basename(filename) !== 'secrets.h'
});
const apiKey = 'a'.repeat(64), signingKey = 'b'.repeat(64);
await writeFile(path.join(sketch, 'secrets.h'), `#pragma once
#define SIAGA_WIFI_SSID "FirmwareVerification"
#define SIAGA_WIFI_PASSWORD "verification-only"
#define SIAGA_SERVER_HOST ""
#define SIAGA_API_KEY "${apiKey}"
#define SIAGA_SIGNING_KEY "${signingKey}"
#define SIAGA_SERVER_PORT 3000
`);
const baselineSource = await readFile(path.join(baseline, 'siaga_lora_rx.ino'), 'utf8');
const crc = baselineSource.match(/uint16_t calculateCRC16\(const String &data\) \{[\s\S]*?\n\}/)?.[0];
assert.ok(crc, 'Baseline CRC function must be present');
await writeFile(path.join(output, 'baseline_crc.h'), crc.replace('calculateCRC16', 'originalCRC16'));
const baselineHashes = {};
for (const name of ['siaga_lora_rx.ino', 'telemetry.h']) {
  const original = await readFile(path.join(baseline, name), 'utf8');
  const current = await readFile(path.join(sketch, name), 'utf8');
  const comments = source => source.split(/\r?\n/).filter(line => /^\s*\/\//.test(line));
  let index = 0;
  const currentComments = comments(current);
  for (const comment of comments(original)) {
    index = currentComments.indexOf(comment, index);
    assert.ok(index >= 0, `Original comment preserved in ${name}: ${comment}`);
    ++index;
  }
  baselineHashes[name] = createHash('sha256').update(original).digest('hex');
}

const bearssl = path.join(core, 'tools', 'sdk', 'ssl', 'bearssl');
const includes = ['-I', path.join(root, 'firmware', 'verification', 'stubs'), '-I', output,
  '-I', sketch, '-I', path.join(bearssl, 'inc'), '-I', path.join(bearssl, 'src'),
  '-I', path.join(core, 'tools', 'sdk', 'include')];
const objects = [];
for (const [index, source] of ['hash/sha2small.c', 'mac/hmac.c', 'codec/dec32be.c', 'codec/enc32be.c'].entries()) {
  const object = path.join(output, `bearssl-${index}.o`);
  await run(compiler, ['-x', 'c', '-std=c99', '-O2', ...includes, '-c', path.join(bearssl, 'src', source), '-o', object]);
  objects.push(object);
}
const executable = path.join(output, process.platform === 'win32' ? 'firmware-checks.exe' : 'firmware-checks');
const legacyChecksSource = await readFile(path.join(root, 'firmware', 'verification', 'firmware_checks.cpp'), 'utf8');
const legacyChecksBuildSource = path.join(output, 'firmware_checks_fixed_buffer_fixtures.cpp');
assert.equal((legacyChecksSource.match(/receivedPacket = "";/g) || []).length, 2);
assert.equal((legacyChecksSource.match(/waterStatus = "BAHAYA";/g) || []).length, 1);
assert.equal((legacyChecksSource.match(/waterStatus = "WASPADA";/g) || []).length, 1);
const adaptedLegacyChecks = legacyChecksSource
  .replaceAll('receivedPacket = "";', "receivedPacket[0] = '\\0'; receivedPacketLength = 0;")
  .replace('waterStatus = "BAHAYA";', 'std::strcpy(waterStatus, "BAHAYA");')
  .replace('waterStatus = "WASPADA";', 'std::strcpy(waterStatus, "WASPADA");')
  .replace('lcd.lines[1] == "LoRa: OK #51"', 'lcd.lines[1] == "LoRa #00000033"');
assert.equal((adaptedLegacyChecks.match(/require\s*\(/g) || []).length,
  (legacyChecksSource.match(/require\s*\(/g) || []).length, 'Legacy firmware assertions changed during fixture adaptation');
assert.doesNotMatch(adaptedLegacyChecks, /receivedPacket = "";|waterStatus = "(?:BAHAYA|WASPADA)";/,
  'All fixed-buffer-incompatible assignments must be adapted in the temporary test copy');
assert.equal((legacyChecksSource.match(/lcd\.lines\[1\] == "LoRa: OK #51"/g) || []).length, 1);
assert.doesNotMatch(adaptedLegacyChecks, /lcd\.lines\[1\] == "LoRa: OK #51"/,
  'Legacy LCD assertion must match the compact hexadecimal display in the temporary test copy');
await writeFile(legacyChecksBuildSource, adaptedLegacyChecks);
await run(compiler, ['-std=c++17', '-O2', '-Wall', '-Wextra', ...includes,
  // Original assertions exercise the supported 1-second option; default 3-second behavior
  // is exercised separately by simulate-receiver.mjs, without changing these tests.
  '-DSIAGA_SEND_INTERVAL_MS=1000', '-DSIAGA_WIFI_STARTUP_MS=0',
  legacyChecksBuildSource, ...objects, '-o', executable]);
const native = await run(executable, [], { timeout: 60000 });
process.stdout.write(native.stderr);
const measurements = JSON.parse(native.stdout);

// Exercise actual C++ firmware request bytes against Node's independent HMAC and backend.
const service = await createApplication({
  host: '127.0.0.1', port: 0, discoveryPort: 0, apiKey, signingKey,
  staleMs: 2000, sensorHeight: null, retentionDays: 30, maxViewers: 2,
  storageDir: path.join(output, 'server-storage'), publicDir: path.join(root, 'public'), demo: false
});
try {
  await service.listen();
  const port = service.server.address().port;
  const url = `http://127.0.0.1:${port}`;
  const nonce = await (await fetch(`${url}/api/session`, { headers: { 'X-API-Key': apiKey } })).text();
  const { stdout: encoded } = await run(executable, ['--request', nonce, String(port), '1']);
  const request = Buffer.from(encoded.trim(), 'hex').toString('utf8');
  await writeFile(path.join(output, 'synthetic-request.http'), request);
  const split = request.indexOf('\r\n\r\n');
  assert.ok(split > 0, 'HTTP header terminator');
  const body = request.slice(split + 4);
  const headers = Object.fromEntries(request.slice(0, split).split('\r\n').slice(1).map(line => {
    const colon = line.indexOf(':'); return [line.slice(0, colon), line.slice(colon + 1).trim()];
  }));
  assert.equal(Number(headers['Content-Length']), Buffer.byteLength(body));
  assert.equal(headers['X-Signature'], createHmac('sha256', signingKey)
    .update(`${nonce}\n1234567890abcdef\n1\n`).update(body).digest('hex'));
  let response = await fetch(`${url}/api/sensor`, { method: 'POST', headers, body });
  assert.equal(response.status, 204, 'Backend accepts C++ firmware signature and payload');
  response = await fetch(`${url}/api/sensor`, { method: 'POST', headers, body });
  assert.equal(response.status, 409, 'Backend still rejects replay');
  assert.equal(service.store.latest.seq, 101);
  measurements.backendChecks = 'C++ signature matches Node HMAC; real backend accepts payload (204) and rejects replay (409)';
} finally {
  await service.close();
}
measurements.environment = { platform: process.platform, arch: process.arch,
  compiler: (await run(compiler, ['--version'])).stdout.split(/\r?\n/)[0],
  core: 'ESP8266 3.1.2', note: 'Desktop model timings, not ESP8266 execution timings' };
measurements.baselineHashes = baselineHashes;
measurements.scheduleUnderTest = { intervalMs: 1000, wifiStartupMs: 0,
  note: 'Unchanged legacy assertions; use simulate-receiver.mjs for default production settings' };
await writeFile(path.join(output, 'measurements.json'), JSON.stringify(measurements, null, 2) + '\n');
console.log(JSON.stringify(measurements, null, 2));
console.log(`Verification artifacts: ${output}`);
