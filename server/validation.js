const FIELDS = ['gps', 'lat', 'lon', 'dist', 'status', 'pump', 'seq', 'rssi'];
const STATUSES = new Set(['AMAN', 'WASPADA', 'BAHAYA', 'GANGGUAN']);

export function validateSensor(body) {
  if (!body || typeof body !== 'object' || Array.isArray(body) ||
      Object.keys(body).length !== FIELDS.length || !FIELDS.every(key => Object.hasOwn(body, key))) {
    return 'Payload harus memuat tepat gps, lat, lon, dist, status, pump, seq, dan rssi.';
  }
  if (!['FIX', 'NOFIX'].includes(body.gps)) return 'Status GPS tidak valid.';
  for (const [key, limit] of [['lat', 90], ['lon', 180]]) {
    if (typeof body[key] !== 'string' || body[key].length > 20 ||
        !/^-?\d{1,3}(?:\.\d{1,12})?$/.test(body[key]) || Math.abs(Number(body[key])) > limit) {
      return `Koordinat ${key} tidak valid.`;
    }
  }
  if (typeof body.dist !== 'number' || !Number.isFinite(body.dist) ||
      (body.dist < 0 && body.dist !== -1) || body.dist > 100000) return 'Jarak sensor tidak valid.';
  if (!STATUSES.has(body.status)) return 'Status air tidak valid.';
  if (body.dist === -1 && body.status !== 'GANGGUAN') return 'Status gangguan tidak sesuai dengan pembacaan jarak.';
  if (!['ON', 'OFF'].includes(body.pump)) return 'Status pompa tidak valid.';
  if (!Number.isSafeInteger(body.seq) || body.seq < 0 || body.seq > 0xffffffff) return 'Nomor paket tidak valid.';
  if (!Number.isInteger(body.rssi) || body.rssi < -160 || body.rssi > 0) return 'RSSI tidak valid.';
  return null;
}
