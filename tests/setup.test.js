import test from 'node:test';
import assert from 'node:assert/strict';
import { copyFile, mkdir, mkdtemp, readFile, rm, stat, writeFile } from 'node:fs/promises';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';
import { tmpdir } from 'node:os';
import path from 'node:path';

const runFile = promisify(execFile);
// Kunci khusus pengujian; bukan kredensial instalasi.
const apiKey = 'a'.repeat(64);
const signingKey = 'b'.repeat(64);
const config = passwordLine => `API_KEY=${apiKey}\r\nSIGNING_KEY=${signingKey}\r\nWIFI_SSID="TestNet"\r\n${passwordLine}\r\nSERVER_HOST=\r\nPORT=3000\r\n`;

async function fixture(t) {
  const directory = await mkdtemp(path.join(tmpdir(), 'siaga-setup-test-'));
  t.after(() => rm(directory, { recursive: true, force: true }));
  await mkdir(path.join(directory, 'scripts'));
  await writeFile(path.join(directory, 'package.json'), '{"type":"module"}\n');
  const script = path.join(directory, 'scripts', 'setup.js');
  await copyFile(new URL('../scripts/setup.js', import.meta.url), script);
  return {
    envPath: path.join(directory, '.env'),
    secretsPath: path.join(directory, 'firmware', 'siaga_lora_rx', 'secrets.h'),
    run: () => runFile(process.execPath, [script], { cwd: directory, timeout: 10000 })
  };
}

test('setup accepts an 8-character custom password and preserves existing keys and .env', async t => {
  const { envPath, secretsPath, run } = await fixture(t);
  const text = config('WIFI_PASSWORD="eight!42"');
  await writeFile(envPath, text);
  await run();
  const header = await readFile(secretsPath, 'utf8');
  assert.ok(header.includes('#define SIAGA_WIFI_SSID "TestNet"\n'));
  assert.ok(header.includes('#define SIAGA_WIFI_PASSWORD "eight!42"\n'));
  assert.ok(header.includes('#define SIAGA_SERVER_HOST ""\n'));
  assert.ok(header.includes(`#define SIAGA_API_KEY "${apiKey}"\n`));
  assert.ok(header.includes(`#define SIAGA_SIGNING_KEY "${signingKey}"\n`));
  assert.equal(await readFile(envPath, 'utf8'), text);
  const before = (await stat(secretsPath)).mtimeMs;
  await run();
  assert.equal((await stat(secretsPath)).mtimeMs, before, 'an unchanged configuration does not rewrite firmware secrets');
});

test('setup preserves spaces, symbols, quotes and backslashes in generated C++', async t => {
  const { envPath, secretsPath, run } = await fixture(t);
  const examples = [
    ['WIFI_PASSWORD="  river #42!  "', '"  river #42!  "'],
    ['WIFI_PASSWORD="river\'s #42"', '"river\'s #42"'],
    [String.raw`WIFI_PASSWORD='Ab"\??/ 9#'`, String.raw`"Ab\"\\\?\?/ 9#"`],
    ['  WIFI_PASSWORD = abc12345 # operator comment', '"abc12345"'],
    [`WIFI_PASSWORD="${'x'.repeat(61)}!#"`, `"${'x'.repeat(61)}!#"`]
  ];
  for (const [line, expectedLiteral] of examples) {
    await writeFile(envPath, '\ufeff' + config(line));
    await run();
    const header = await readFile(secretsPath, 'utf8');
    assert.ok(header.includes(`#define SIAGA_WIFI_PASSWORD ${expectedLiteral}\n`));
  }
});

test('invalid Wi-Fi values identify WIFI_PASSWORD without exposing it or overwriting secrets', async t => {
  const { envPath, secretsPath, run } = await fixture(t);
  await writeFile(envPath, config('WIFI_PASSWORD="original42"'));
  await run();
  const original = await readFile(secretsPath, 'utf8');
  const examples = [
    ['', /WIFI_PASSWORD.*8–63/],
    ['WIFI_PASSWORD="abc1234"', /WIFI_PASSWORD.*8–63/],
    [`WIFI_PASSWORD="${'x'.repeat(64)}"`, /WIFI_PASSWORD.*8–63/],
    ['WIFI_PASSWORD="sandié123"', /WIFI_PASSWORD.*ASCII/],
    ['WIFI_PASSWORD="sandi\t123"', /WIFI_PASSWORD.*ASCII/],
    ['WIFI_PASSWORD="sandi\n123"', /WIFI_PASSWORD.*ASCII/]
  ];
  for (const [line, message] of examples) {
    await writeFile(envPath, config(line));
    await assert.rejects(run(), error => {
      assert.equal(error.code, 1);
      assert.match(error.stderr, message);
      assert.ok(!error.stderr.includes(apiKey));
      assert.ok(!error.stderr.includes(signingKey));
      return true;
    });
    assert.equal(await readFile(secretsPath, 'utf8'), original);
  }
});

test('setup requires WIFI_SSID in non-interactive mode and validates SERVER_HOST', async t => {
  const { envPath, secretsPath, run } = await fixture(t);
  await writeFile(envPath, `API_KEY=${apiKey}\r\nSIGNING_KEY=${signingKey}\r\nWIFI_PASSWORD="eight!42"\r\nPORT=3000\r\n`);
  await assert.rejects(run(), error => {
    assert.match(error.stderr, /WIFI_SSID/);
    return true;
  });
  assert.equal(await stat(secretsPath).then(() => true, () => false), false);
  await writeFile(envPath, config('WIFI_PASSWORD="eight!42"').replace('SERVER_HOST=', 'SERVER_HOST=example.com'));
  await assert.rejects(run(), error => {
    assert.match(error.stderr, /SERVER_HOST/);
    return true;
  });
});

test('setup still rejects invalid or identical API credentials with specific errors', async t => {
  const { envPath, secretsPath, run } = await fixture(t);
  const valid = config('WIFI_PASSWORD="eight!42"');
  const examples = [
    [valid.replace(apiKey, 'a'.repeat(31)), /API_KEY.*32–128/],
    [valid.replace(signingKey, 'b'.repeat(31)), /SIGNING_KEY.*32–128/],
    [valid.replace(signingKey, apiKey), /API_KEY dan SIGNING_KEY harus berbeda/],
    [valid.replace('PORT=3000', 'PORT=3000\n#define INJECTED 1'), null],
    [valid.replace('PORT=3000', 'PORT="3000; injected"'), /PORT.*1–65535/]
  ];
  for (const [text, message] of examples) {
    await writeFile(envPath, text);
    if (message === null) {
      await run();
      assert.ok(!(await readFile(secretsPath, 'utf8')).includes('INJECTED'));
    } else {
      await assert.rejects(run(), error => {
        assert.match(error.stderr, message);
        assert.ok(!error.stderr.includes(apiKey));
        assert.ok(!error.stderr.includes(signingKey));
        return true;
      });
    }
  }
});
