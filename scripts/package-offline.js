import { mkdir, readFile, writeFile, cp, stat, readdir, rm } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const root = fileURLToPath(new URL('../', import.meta.url));
const version = 'v24.24.0';
const base = `https://nodejs.org/dist/${version}`;
const target = path.join(root, 'dist', 'SIAGA-LoRa-Windows-x64');
await mkdir(target, { recursive: true });
const secrets = [path.join(target, '.env'), path.join(target, 'firmware', 'siaga_lora_rx', 'secrets.h')];
for (const secret of secrets) {
  try { await stat(secret); throw new Error('Folder distribusi berisi konfigurasi privat. Gunakan folder distribusi baru.'); }
  catch (error) { if (error.code !== 'ENOENT') throw error; }
}
await rm(target, { recursive: true, force: true });
await mkdir(target, { recursive: true });
const checksumText = await fetch(`${base}/SHASUMS256.txt`).then(response => {
  if (!response.ok) throw new Error('Tidak dapat mengambil checksum runtime.');
  return response.text();
});
const expected = checksumText.split('\n').find(line => line.endsWith('  win-x64/node.exe'))?.split('  ')[0];
if (!/^[a-f0-9]{64}$/.test(expected || '')) throw new Error('Checksum runtime tidak ditemukan.');
const executable = await fetch(`${base}/win-x64/node.exe`).then(async response => {
  if (!response.ok) throw new Error('Tidak dapat mengunduh runtime Windows.');
  return Buffer.from(await response.arrayBuffer());
});
if (createHash('sha256').update(executable).digest('hex') !== expected) throw new Error('Checksum runtime tidak cocok.');
const runtime = path.join(target, 'runtime');
await mkdir(runtime, { recursive: true });
await writeFile(path.join(runtime, 'node.exe'), executable);
const license = await fetch(`https://raw.githubusercontent.com/nodejs/node/${version}/LICENSE`).then(response => {
  if (!response.ok) throw new Error('Tidak dapat mengambil lisensi runtime.');
  return response.text();
});
await writeFile(path.join(runtime, 'NODE-LICENSE.txt'), license);
const excluded = new Set(['.env', 'dist', 'runtime', 'server/storage', 'demo/storage', 'firmware/siaga_lora_rx/secrets.h']);
for (const name of ['package.json', 'package-lock.json', '.env.example', '.gitignore', '.github', 'mulai.bat', 'demo.bat', 'README.md', 'INSTALASI.md', 'server', 'public', 'demo', 'scripts', 'firmware', 'windows', 'tests', 'node_modules']) {
  await cp(path.join(root, name), path.join(target, name), {
    recursive: true,
    filter: source => !excluded.has(path.relative(root, source).split(path.sep).join('/'))
  });
}
// Manifest seluruh isi paket memungkinkan pemeriksaan setelah dipindahkan.
const lines = [];
async function manifest(directory) {
  for (const entry of (await readdir(directory, { withFileTypes: true })).sort((a, b) => a.name.localeCompare(b.name))) {
    const filename = path.join(directory, entry.name);
    if (entry.isDirectory()) await manifest(filename);
    else if (entry.name !== 'SHA256SUMS.txt') lines.push(`${createHash('sha256').update(await readFile(filename)).digest('hex')}  ${path.relative(target, filename).replaceAll('\\', '/')}`);
  }
}
await manifest(target);
await writeFile(path.join(target, 'SHA256SUMS.txt'), lines.join('\n') + '\n');
const archive = path.join(root, 'dist', 'SIAGA-LoRa-Windows-x64.zip');
const escapedTarget = target.replaceAll("'", "''");
const escapedArchive = archive.replaceAll("'", "''");
const zip = spawnSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
  `Compress-Archive -Path '${escapedTarget}\\*' -DestinationPath '${escapedArchive}' -CompressionLevel Optimal -Force`],
{ encoding: 'utf8', windowsHide: true });
if (zip.status !== 0) throw new Error(`Tidak dapat membuat paket ZIP: ${zip.stderr || zip.error?.message || zip.status}`);
console.log(`Paket offline siap: ${archive}`);
console.log(`Runtime Node.js ${version} Windows x64 telah diverifikasi SHA-256.`);
