import { createHmac, randomBytes, timingSafeEqual } from 'node:crypto';

export function constantEqual(a, b) {
  const left = Buffer.from(a || '');
  const right = Buffer.from(b || '');
  return left.length === right.length && timingSafeEqual(left, right);
}

export function limiter({ limit, windowMs, maxEntries = 512 }) {
  const entries = new Map();
  return (req, res, next) => {
    const now = Date.now();
    const ip = req.socket.remoteAddress;
    let entry = entries.get(ip);
    if (!entry || now >= entry.reset) {
      if (entries.size >= maxEntries) {
        for (const [key, value] of entries) if (now >= value.reset) entries.delete(key);
        if (entries.size >= maxEntries && !entries.has(ip)) return res.status(503).json({ error: 'Server sibuk.' });
      }
      entry = { count: 0, reset: now + windowMs };
      entries.set(ip, entry);
    }
    if (++entry.count > limit) {
      res.set('Retry-After', String(Math.ceil((entry.reset - now) / 1000)));
      return res.status(429).json({ error: 'Terlalu banyak permintaan. Coba kembali sebentar lagi.' });
    }
    next();
  };
}

export function createSensorAuth(config) {
  const nonce = randomBytes(16).toString('hex');
  const sessions = new Map();
  const apiKey = (req, res, next) => {
    if (!constantEqual(req.get('X-API-Key'), config.apiKey)) {
      return res.status(401).json({ error: 'Kunci sensor tidak valid.' });
    }
    next();
  };
  const signature = (req, res, next) => {
    const boot = req.get('X-Device-Boot') || '';
    const counter = req.get('X-Counter') || '';
    const supplied = req.get('X-Signature') || '';
    if (req.get('X-Server-Nonce') !== nonce) {
      return res.status(409).json({ error: 'Sesi server berubah. Ambil sesi baru.' });
    }
    if (!/^[a-f0-9]{16}$/.test(boot) || !/^[1-9]\d{0,9}$/.test(counter) ||
        Number(counter) > 0xffffffff || !/^[a-f0-9]{64}$/.test(supplied)) {
      return res.status(401).json({ error: 'Tanda tangan sensor tidak valid.' });
    }
    const expected = createHmac('sha256', config.signingKey)
      .update(`${nonce}\n${boot}\n${counter}\n`).update(req.rawBody).digest('hex');
    if (!constantEqual(expected, supplied)) return res.status(401).json({ error: 'Tanda tangan sensor tidak valid.' });
    if ((sessions.get(boot) || 0) >= Number(counter)) {
      return res.status(409).json({ error: 'Kiriman ulang ditolak.' });
    }
    if (!sessions.has(boot) && sessions.size >= 128) {
      return res.status(503).json({ error: 'Batas sesi sensor tercapai. Mulai ulang server.' });
    }
    sessions.set(boot, Number(counter));
    next();
  };
  return { nonce, apiKey, signature };
}
