import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { cp, mkdtemp, readFile, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../', import.meta.url));
const source = path.join(root, 'firmware', 'siaga_lora_rx');
const cli = process.env.ARDUINO_CLI || 'arduino-cli';
const ignorePath = 'firmware/siaga_lora_rx/secrets.h';
const ignore = await readFile(path.join(root, '.gitignore'), 'utf8');
assert.match(ignore, /^firmware\/siaga_lora_rx\/secrets\.h\s*$/m,
  '.gitignore must exclude the real firmware secrets file');
execFileSync('git', ['check-ignore', '--no-index', '-q', ignorePath], { cwd: root, stdio: 'ignore' });

const temporary = await mkdtemp(path.join(tmpdir(), 'siaga-esp8266-ci-'));
const sketch = path.join(temporary, 'siaga_lora_rx');
await cp(source, sketch, { recursive: true, filter: filename => path.basename(filename) !== 'secrets.h' });
await writeFile(path.join(sketch, 'secrets.h'), `#pragma once
#define SIAGA_WIFI_SSID "CI-Synthetic"
#define SIAGA_WIFI_PASSWORD "synthetic-only"
#define SIAGA_SERVER_HOST ""
#define SIAGA_API_KEY "${'a'.repeat(64)}"
#define SIAGA_SIGNING_KEY "${'b'.repeat(64)}"
#define SIAGA_SERVER_PORT 3000
`);
execFileSync(cli, ['compile', '--fqbn', 'esp8266:esp8266:nodemcuv2', '--warnings', 'all', sketch], {
  cwd: root, stdio: 'inherit', env: process.env
});
console.log('ESP8266 NodeMCU CI build passed with temporary synthetic secrets.');
