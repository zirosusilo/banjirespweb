const COLORS = { AMAN: '#187448', WASPADA: '#be8a12', BAHAYA: '#bd3441', GANGGUAN: '#83618e' };
export class WaterChart {
  constructor(canvas) {
    this.canvas = canvas;
    this.records = [];
    this.height = null;
    this.observer = new ResizeObserver(() => this.draw());
    this.observer.observe(canvas.parentElement);
  }
  set(records, height) { this.records = records; this.height = height; this.draw(); }
  draw() {
    const { canvas } = this;
    const width = canvas.clientWidth;
    const height = canvas.clientHeight;
    if (!width || !height) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    canvas.width = Math.floor(width * dpr);
    canvas.height = Math.floor(height * dpr);
    const ctx = canvas.getContext('2d');
    ctx.scale(dpr, dpr);
    const pad = { top: 14, left: 42, right: 12, bottom: 30 };
    const w = width - pad.left - pad.right;
    const h = height - pad.top - pad.bottom;
    const values = this.records.map(record => record.dist < 0 ? null : this.height === null ? record.dist :
      record.dist <= this.height ? this.height - record.dist : null);
    const valid = values.filter(value => value !== null);
    const min = valid.length ? Math.max(0, Math.floor(Math.min(...valid) / 10) * 10) : 0;
    const max = Math.max(min + 10, Math.ceil((Math.max(...valid, 0) * 1.15) / 10) * 10);
    const x = i => pad.left + (values.length <= 1 ? w / 2 : i / (values.length - 1) * w);
    const y = value => pad.top + h - (value - min) / (max - min) * h;
    ctx.font = '10px Segoe UI, sans-serif';
    ctx.textAlign = 'right';
    ctx.fillStyle = '#84948b';
    for (let i = 0; i <= 4; i++) {
      const value = min + (max - min) * i / 4;
      const py = y(value);
      ctx.beginPath(); ctx.moveTo(pad.left, py); ctx.lineTo(width - pad.right, py);
      ctx.strokeStyle = '#e9efeb'; ctx.lineWidth = 1; ctx.stroke();
      ctx.fillText(Number(value.toFixed(1)), pad.left - 10, py + 3);
    }
    const color = COLORS[this.records.at(-1)?.status] || COLORS.AMAN;
    // Setiap rangkaian dipisah ketika sensor tidak valid; celah tidak diisi.
    let segment = [];
    const paintSegment = () => {
      if (!segment.length) return;
      ctx.beginPath();
      segment.forEach(([px, py], index) => index ? ctx.lineTo(px, py) : ctx.moveTo(px, py));
      ctx.lineWidth = 2.5; ctx.strokeStyle = color; ctx.lineJoin = 'round'; ctx.stroke();
      const gradient = ctx.createLinearGradient(0, pad.top, 0, pad.top + h);
      gradient.addColorStop(0, color + '24'); gradient.addColorStop(1, color + '02');
      ctx.lineTo(segment.at(-1)[0], pad.top + h); ctx.lineTo(segment[0][0], pad.top + h); ctx.closePath();
      ctx.fillStyle = gradient; ctx.fill();
      segment = [];
    };
    values.forEach((value, index) => {
      if (value === null) { paintSegment(); return; }
      // Jeda paket panjang terlihat sebagai putusnya garis.
      if (index && Date.parse(this.records[index].receivedAt) - Date.parse(this.records[index - 1].receivedAt) > 10000) paintSegment();
      segment.push([x(index), y(value)]);
    });
    paintSegment();
    values.forEach((value, index) => {
      if (value === null) return;
      ctx.beginPath(); ctx.arc(x(index), y(value), index === values.length - 1 ? 4 : 2, 0, Math.PI * 2);
      ctx.fillStyle = COLORS[this.records[index].status] || color; ctx.fill();
    });
    ctx.fillStyle = '#84948b';
    const time = record => new Date(record.receivedAt).toLocaleTimeString('id-ID', { hour: '2-digit', minute: '2-digit', second: '2-digit' });
    if (this.records.length) {
      ctx.textAlign = 'left'; ctx.fillText(time(this.records[0]), pad.left, height - 6);
      ctx.textAlign = 'right'; ctx.fillText(time(this.records.at(-1)), width - pad.right, height - 6);
    }
  }
}
