import assert from 'node:assert/strict';
import { execFile } from 'node:child_process';
import { cp, mkdir, mkdtemp, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';

const run = promisify(execFile);
const root = fileURLToPath(new URL('../', import.meta.url));
const [core, compiler = 'g++', outputDirectory] = process.argv.slice(2);
if (!core) throw new Error('Usage: node scripts/simulate-receiver.mjs <ESP8266 core 3.1.2 directory> [g++ executable] [output directory]');
const output = outputDirectory || await mkdtemp(path.join(tmpdir(), 'siaga-receiver-model-'));
await mkdir(output, { recursive: true });
const sketch = path.join(output, 'sketch');
await cp(path.join(root, 'firmware', 'siaga_lora_rx'), sketch, {
  recursive: true, filter: filename => path.basename(filename) !== 'secrets.h'
});
await writeFile(path.join(sketch, 'secrets.h'), `#pragma once
#define SIAGA_WIFI_SSID "ReceiverSimulation"
#define SIAGA_WIFI_PASSWORD "simulation-only"
#define SIAGA_SERVER_HOST ""
#define SIAGA_API_KEY "${'a'.repeat(64)}"
#define SIAGA_SIGNING_KEY "${'b'.repeat(64)}"
#define SIAGA_SERVER_PORT 3000
`);
const bearssl = path.join(core, 'tools', 'sdk', 'ssl', 'bearssl');
const includes = ['-I', path.join(root, 'firmware', 'verification', 'stubs'), '-I', sketch,
  '-I', path.join(bearssl, 'inc'), '-I', path.join(bearssl, 'src'), '-I', path.join(core, 'tools', 'sdk', 'include')];
const objects = [];
for (const [index, source] of ['hash/sha2small.c', 'mac/hmac.c', 'codec/dec32be.c', 'codec/enc32be.c'].entries()) {
  const object = path.join(output, `bearssl-${index}.o`);
  await run(compiler, ['-x', 'c', '-std=c99', '-O2', ...includes, '-c', path.join(bearssl, 'src', source), '-o', object]);
  objects.push(object);
}
const executable = path.join(output, process.platform === 'win32' ? 'receiver-simulation.exe' : 'receiver-simulation');
const safetyExecutable = path.join(output, process.platform === 'win32' ? 'receiver-safety-checks.exe' : 'receiver-safety-checks');
const compile = await run(compiler, ['-std=c++17', '-O2', '-Wall', '-Wextra', ...includes,
  path.join(root, 'firmware', 'verification', 'receiver_simulation.cpp'), ...objects, '-o', executable]);
process.stderr.write(compile.stderr);
const safetyCompile = await run(compiler, ['-std=c++17', '-O2', '-Wall', '-Wextra', ...includes,
  path.join(root, 'firmware', 'verification', 'receiver_safety_checks.cpp'), ...objects, '-o', safetyExecutable]);
process.stderr.write(safetyCompile.stderr);
const safety = await run(safetyExecutable, [], { timeout: 60000, maxBuffer: 1024 * 1024 });
process.stderr.write(safety.stderr);
const safetyResults = JSON.parse(safety.stdout);
assert.equal(safetyResults.safetyChecksPassed, 5);
console.log('PASS safety regression checks');
const scenarios = [];
for (const name of ['usb-only', 'lcd-startup', 'full-uart', 'steady-hour', 'network-failures', 'wifi-absent', 'malformed-input', 'rollover', 'counter-renewal']) {
  const result = await run(executable, [name], { timeout: 60000, maxBuffer: 1024 * 1024 });
  scenarios.push(JSON.parse(result.stdout));
  console.log(`PASS ${name}`);
}
assert.equal(scenarios.length, 9);
const results = {
  measuredAt: new Date().toISOString(), scenariosPassed: scenarios.length, ...safetyResults,
  defaults: { telemetryIntervalMs: 3000, wifiStartupMs: 3000, wifiRetryMs: 30000, httpDeadlineMs: 500 },
  model: 'Actual sketch and BearSSL; modeled millisecond clock, 9600-baud 8N1 input, 512-byte RX queue, serialized 115200-baud logging, TCP callbacks and 1050-ms LCD initialization',
  limits: 'No emulation of ESP CPU, SDK/radio interrupts, heap, watchdog, USB, power or RF. Modeled elapsed time and loop gaps are not ESP timings.',
  scenarios
};
await writeFile(path.join(output, 'simulation-results.json'), JSON.stringify(results, null, 2) + '\n');
console.log(JSON.stringify(results, null, 2));
