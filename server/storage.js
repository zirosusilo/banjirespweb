import { mkdir, readdir, open, appendFile, stat, unlink } from 'node:fs/promises';
import { createReadStream } from 'node:fs';
import { createInterface } from 'node:readline';
import path from 'node:path';
import { validateSensor } from './validation.js';

const LOG_NAME = /^\d{4}-\d{2}-\d{2}(?:-\d{3})?\.jsonl$/;
const SEGMENT_BYTES = 8 * 1024 * 1024;

export class LogStore {
  constructor(directory, retentionDays = 30) {
    this.directory = directory;
    this.retentionDays = retentionDays;
    this.history = [];
    this.queue = Promise.resolve();
    this.pending = 0;
    this.day = '';
    this.segment = 0;
    this.bytes = 0;
  }

  async init() {
    await mkdir(this.directory, { recursive: true });
    await this.prune();
    const files = await this.files();
    for (const name of files.reverse()) {
      const handle = await open(this.resolve(name), 'r');
      try {
        const { size } = await handle.stat();
        const start = Math.max(0, size - 128 * 1024);
        const buffer = Buffer.alloc(size - start);
        await handle.read(buffer, 0, buffer.length, start);
        const lines = buffer.toString('utf8').split('\n');
        if (start) lines.shift();
        const found = [];
        for (const line of lines) {
          if (!line) continue;
          try {
            const record = JSON.parse(line);
            const { receivedAt, id, ...payload } = record;
            if (validateSensor(payload) === null && typeof id === 'string' &&
                typeof receivedAt === 'string' && Number.isFinite(Date.parse(receivedAt))) found.push(record);
          } catch { /* Abaikan baris terakhir yang terpotong saat listrik mati. */ }
        }
        this.history = [...found, ...this.history].slice(-50);
        if (this.history.length >= 50) break;
      } finally { await handle.close(); }
    }
  }

  resolve(name) {
    if (!LOG_NAME.test(name)) throw new Error('Nama log tidak valid.');
    return path.join(this.directory, name);
  }

  async files() {
    return (await readdir(this.directory)).filter(name => LOG_NAME.test(name)).sort();
  }

  async prune() {
    const cutoff = new Date(Date.now() - this.retentionDays * 86400000).toISOString().slice(0, 10);
    for (const name of await this.files()) {
      if (name.slice(0, 10) < cutoff) await unlink(this.resolve(name));
    }
  }

  append(record) {
    if (this.pending >= 32) return Promise.reject(Object.assign(new Error('Antrean penyimpanan penuh.'), { status: 503 }));
    this.pending++;
    const operation = this.queue.then(async () => {
      const day = record.receivedAt.slice(0, 10);
      if (day !== this.day) {
        await this.prune();
        const today = (await this.files()).filter(name => name.startsWith(day));
        const last = today.at(-1);
        this.day = day;
        this.segment = last ? Number(last.slice(11, 14)) || 0 : 0;
        this.bytes = last ? (await stat(this.resolve(last))).size : 0;
        // Pastikan rekaman baru tidak menempel pada baris lama yang terpotong.
        if (last && this.bytes) {
          const handle = await open(this.resolve(last), 'r');
          try {
            const end = Buffer.alloc(1);
            await handle.read(end, 0, 1, this.bytes - 1);
            if (end[0] !== 10) {
              await appendFile(this.resolve(last), '\n');
              this.bytes++;
            }
          } finally { await handle.close(); }
        }
      }
      const line = JSON.stringify(record) + '\n';
      if (this.bytes + Buffer.byteLength(line) > SEGMENT_BYTES) {
        this.segment++;
        this.bytes = 0;
      }
      if (this.segment > 999) throw new Error('Batas log harian tercapai.');
      const name = `${day}-${String(this.segment).padStart(3, '0')}.jsonl`;
      await appendFile(this.resolve(name), line, { encoding: 'utf8', flush: true });
      this.bytes += Buffer.byteLength(line);
      this.history.push(record);
      if (this.history.length > 50) this.history.shift();
      return record;
    });
    this.queue = operation.catch(() => {}).finally(() => { this.pending--; });
    return operation;
  }

  async list() {
    return Promise.all((await this.files()).reverse().map(async name => ({
      name, bytes: (await stat(this.resolve(name))).size
    })));
  }

  async *records(name) {
    const input = createReadStream(this.resolve(name), { encoding: 'utf8' });
    const lines = createInterface({ input, crlfDelay: Infinity });
    try {
      for await (const line of lines) {
        try { yield JSON.parse(line); } catch { /* Baris rusak tidak diekspor. */ }
      }
    } finally { lines.close(); input.destroy(); }
  }

  get latest() { return this.history.at(-1) || null; }
}
