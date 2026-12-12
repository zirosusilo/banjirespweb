import { Alarm } from './audio.js';
import { WaterChart } from './chart.js';

const $ = id => document.getElementById(id);
const labels = { AMAN: 'Aman', WASPADA: 'Siaga', BAHAYA: 'Bahaya', GANGGUAN: 'Gangguan', waiting: 'Menunggu data' };
const descriptions = {
  AMAN: 'Kondisi air dilaporkan aman. Pemantauan tetap berlangsung.',
  WASPADA: 'Air berada pada kondisi siaga. Pantau perubahan dan bersiap.',
  BAHAYA: 'Kondisi bahaya terdeteksi. Segera ikuti arahan petugas setempat.',
  GANGGUAN: 'Perangkat melaporkan gangguan. Periksa sensor dan pembacaannya.',
  waiting: 'Dashboard siap. Data akan muncul setelah paket sensor diterima.'
};
const alarm = new Alarm();
const chart = new WaterChart($('water-chart'));
let latest = null;
let history = [];
let config = { staleMs: 10000, sensorHeight: null };
let serverOffset = 0;
let serverConnected = false;
let lastConnection = 'waiting';
let lastStatus = null;
let serverId = null;
let localHeight = null;
let demoToken = null;
let lastSnapshot = null;
let seenFirstSnapshot = false;
const events = [];

try {
  const value = JSON.parse(localStorage.getItem('siaga.sensorHeight'));
  if (typeof value === 'number' && value > 0 && value <= 100000) localHeight = value;
} catch {}
const height = () => localHeight ?? config.sensorHeight;
const formatNumber = value => value === null || !Number.isFinite(value) ? '—' : value.toLocaleString('id-ID', { maximumFractionDigits: 1, minimumFractionDigits: 1 });
const dateTime = value => new Date(value).toLocaleString('id-ID', { day: '2-digit', month: 'short', hour: '2-digit', minute: '2-digit', second: '2-digit' });
const measurement = record => !record || record.dist < 0 ? null : height() === null ? record.dist :
  record.dist <= height() ? height() - record.dist : null;
const age = () => config.lastLiveAt ? Math.max(0, Date.now() + serverOffset - config.lastLiveAt) : null;
const isLive = () => serverConnected && config.connection === 'live' && age() !== null && age() <= config.staleMs;

function toast(message, tone = 'normal') {
  const region = $('toast-region');
  if (region.children.length >= 3) region.firstElementChild.remove();
  const item = document.createElement('div');
  item.className = 'toast'; item.dataset.tone = tone;
  const text = document.createElement('p'); text.textContent = message;
  const close = document.createElement('button');
  close.type = 'button'; close.textContent = '×'; close.setAttribute('aria-label', 'Tutup pemberitahuan');
  close.addEventListener('click', () => item.remove());
  item.append(text, close); region.append(item);
  setTimeout(() => item.remove(), tone === 'normal' ? 6000 : 10000);
}

function addEvent(message, tone) {
  events.unshift({ message, tone, at: new Date().toISOString() });
  if (events.length > 30) events.pop();
  $('event-count').textContent = events.length;
  const list = document.createDocumentFragment();
  for (const event of events) {
    const li = document.createElement('li'); li.dataset.tone = event.tone || '';
    const text = document.createElement('span'); text.textContent = event.message;
    const time = document.createElement('time'); time.dateTime = event.at; time.textContent = dateTime(event.at);
    li.append(text, time); list.append(li);
  }
  $('event-list').replaceChildren(list);
}

function applyInfo(info) {
  if (Number.isFinite(info.serverTime)) serverOffset = info.serverTime - Date.now();
  if (serverId && info.serverId !== serverId) addEvent('Server dimulai ulang. Riwayat dimuat kembali.');
  serverId = info.serverId || serverId;
  config = { ...config, ...info };
  $('demo-label').hidden = !config.demo;
  $('footer-mode').textContent = config.demo ? 'Simulasi · penyimpanan terpisah' : 'Jaringan lokal · tanpa layanan cloud';
  $('retention-note').textContent = `Log tersimpan otomatis selama ${config.retentionDays || 30} hari. Berkas besar dibagi per bagian.`;
  if (document.activeElement !== $('sensor-height')) $('sensor-height').value = height() ?? '';
  updateConnection();
}

function updateConnection() {
  const state = isLive() ? 'live' : !config.lastLiveAt ? 'waiting' : 'stale';
  if (serverConnected && state !== lastConnection) {
    if (state === 'stale' && lastConnection === 'live') {
      toast('Data LoRa berhenti diterima. Pembacaan terakhir tetap ditampilkan.', 'warning');
      addEvent('Data LoRa terlambat. Periksa pemancar dan receiver.', 'WASPADA');
    } else if (state === 'live') {
      if (lastConnection === 'stale') toast('Data LoRa kembali diterima. Pemantauan dilanjutkan.');
      addEvent(lastConnection === 'waiting' ? 'Paket sensor pertama diterima.' : 'Koneksi data sensor pulih.', 'AMAN');
    }
    lastConnection = state;
  }
  $('server-connection').dataset.state = serverConnected ? 'live' : 'offline';
  $('server-label').textContent = serverConnected ? 'Server terhubung' : 'Menghubungkan ulang';
  $('lora-value').textContent = state === 'live' ? 'Terhubung' : state === 'stale' ? 'Data terhenti' : 'Menunggu';
  $('stale-badge').hidden = !latest || state === 'live';
  $('status-banner').dataset.stale = String(Boolean(latest && state !== 'live'));
  const problems = [];
  if (!serverConnected) problems.push('Koneksi server terputus. Menghubungkan ulang otomatis.');
  else if (state === 'stale') problems.push('Belum ada paket baru. Nilai di layar adalah pembacaan terakhir, bukan kondisi terkini.');
  else if (state === 'waiting' && latest) problems.push('Riwayat dimuat. Menunggu paket baru dari receiver.');
  if (config.storageHealthy === false) problems.push('Log tidak dapat ditulis. Operator perlu memeriksa ruang dan izin penyimpanan.');
  $('system-notice').hidden = !problems.length;
  $('system-notice').textContent = problems.join(' ');
  const seconds = latest ? Math.max(0, Math.floor((Date.now() + serverOffset - Date.parse(latest.receivedAt)) / 1000)) : null;
  $('reading-age').textContent = seconds === null ? '' : seconds < 60 ? `${seconds} detik lalu` : seconds < 3600 ? `${Math.floor(seconds / 60)} menit lalu` : `${Math.floor(seconds / 3600)} jam lalu`;
  alarm.update(isLive() && latest?.dist >= 0 ? latest.status : null);
  $('sound-status').textContent = alarm.enabled ? 'Alarm suara aktif · pertahankan layar terbuka' : 'Alarm suara belum aktif';
}

function render() {
  const calibrated = height() !== null;
  $('measurement-label').textContent = calibrated ? 'TINGGI AIR' : 'JARAK SENSOR';
  $('table-measurement').textContent = calibrated ? 'Tinggi air' : 'Jarak sensor';
  $('chart-caption').textContent = `${calibrated ? 'Tinggi air' : 'Jarak sensor'} (cm) · waktu penerimaan`;
  $('water-chart').setAttribute('aria-label', `Grafik ${calibrated ? 'tinggi air' : 'jarak sensor'} dalam cm. Tabel di bawah menyediakan nilai lengkap.`);
  const status = latest ? latest.dist < 0 ? 'GANGGUAN' : latest.status : 'waiting';
  $('status-banner').dataset.status = status;
  $('status-title').textContent = labels[status] || 'Menunggu data';
  $('status-description').textContent = descriptions[status];
  $('water-value').textContent = formatNumber(measurement(latest));
  $('measurement-note').textContent = calibrated ? latest && latest.dist > height() ?
    'Jarak melebihi acuan. Periksa kalibrasi.' : `Acuan sensor ${formatNumber(height())} cm dari titik nol.` : 'Belum dikalibrasi · nilai jarak dari perangkat.';
  $('received-time').textContent = latest ? `Diterima ${dateTime(latest.receivedAt)}` : 'Belum ada pembacaan';
  $('pump-value').textContent = latest ? latest.pump === 'ON' ? 'Menyala' : 'Mati' : '—';
  $('pump-detail').textContent = latest ? 'Status terakhir dari perangkat' : 'Menunggu laporan perangkat';
  $('sequence').textContent = latest ? `Paket #${latest.seq}` : 'Belum ada paket';
  $('rssi').textContent = latest && latest.rssi !== 0 ? `${latest.rssi} dBm` : '';
  const gpsFix = latest?.gps === 'FIX';
  $('gps-value').textContent = gpsFix ? 'GPS terkunci' : 'GPS belum terkunci';
  $('coordinates').textContent = gpsFix ? `LAT ${latest.lat}  ·  LON ${latest.lon}` : 'LAT —  ·  LON —';
  $('map-link').hidden = !gpsFix;
  if (gpsFix) $('map-link').href = `https://www.openstreetmap.org/?mlat=${encodeURIComponent(latest.lat)}&mlon=${encodeURIComponent(latest.lon)}#map=17/${encodeURIComponent(latest.lat)}/${encodeURIComponent(latest.lon)}`;
  $('map-note').textContent = gpsFix ? 'Peta memerlukan internet; koordinat tersedia offline.' : 'Koordinat tersedia setelah GPS mendapat FIX.';
  $('chart-empty').hidden = history.some(record => measurement(record) !== null);
  chart.set(history, height());
  const rows = document.createDocumentFragment();
  for (const record of [...history].reverse()) {
    const tr = document.createElement('tr');
    const values = [dateTime(record.receivedAt), `${formatNumber(measurement(record))} cm`, record.status, record.pump === 'ON' ? 'Menyala' : 'Mati', `#${record.seq}`];
    values.forEach((value, index) => {
      const td = document.createElement('td');
      if (index === 2) {
        const tag = document.createElement('span'); tag.className = 'status-tag'; tag.dataset.status = record.status;
        tag.textContent = labels[record.status]; td.append(tag);
      } else td.textContent = value;
      tr.append(td);
    });
    rows.append(tr);
  }
  if (!history.length) {
    const tr = document.createElement('tr'); const td = document.createElement('td');
    td.colSpan = 5; td.className = 'table-empty'; td.textContent = 'Belum ada data yang diterima.'; tr.append(td); rows.append(tr);
  }
  $('history-body').replaceChildren(rows);
  updateConnection();
}

function sensor(record, notify = true) {
  if (history.some(item => item.id === record.id)) return;
  latest = record; history.push(record); history = history.slice(-50);
  if (notify && lastStatus !== record.status) {
    addEvent(`Status air: ${labels[record.status]}.`, record.status);
    if (record.status === 'BAHAYA') toast('Status air BAHAYA. Segera ikuti arahan petugas.', 'danger');
    else if (record.status === 'WASPADA') toast('Status air SIAGA. Pantau perubahan kondisi.', 'warning');
    else if (record.status === 'GANGGUAN') toast('Perangkat melaporkan gangguan sensor.', 'warning');
  }
  lastStatus = record.status;
  render();
}

const source = new EventSource('/api/events');
source.addEventListener('snapshot', event => {
  const payload = JSON.parse(event.data);
  serverConnected = true;
  const previous = latest;
  applyInfo(payload);
  history = payload.history; latest = payload.latest;
  if (!seenFirstSnapshot) {
    lastConnection = config.connection || 'waiting';
    seenFirstSnapshot = true;
  }
  if (lastSnapshot && previous?.id !== latest?.id) addEvent('Riwayat diperbarui setelah koneksi pulih.');
  lastSnapshot = Date.now(); lastStatus = latest?.status || null;
  render();
  if (config.demo) setupDemo();
});
source.addEventListener('sensor', event => {
  serverConnected = true;
  const payload = JSON.parse(event.data);
  applyInfo(payload); sensor(payload.record);
});
for (const name of ['health', 'heartbeat']) source.addEventListener(name, event => {
  serverConnected = true; applyInfo(JSON.parse(event.data));
});
source.onerror = () => {
  if (serverConnected) { toast('Koneksi ke server terputus. Mencoba tersambung kembali.', 'warning'); addEvent('Koneksi dashboard ke server terputus.', 'WASPADA'); }
  serverConnected = false; updateConnection();
};

$('sound-toggle').addEventListener('click', async () => {
  try {
    if (alarm.enabled) { alarm.disable(); toast('Alarm suara dibisukan pada perangkat ini.'); }
    else { await alarm.enable(); toast('Alarm suara aktif untuk kondisi siaga dan bahaya.'); }
    $('sound-toggle').textContent = alarm.enabled ? 'Bisukan suara' : 'Aktifkan suara';
    $('sound-toggle').setAttribute('aria-pressed', String(alarm.enabled)); updateConnection();
  } catch (error) { toast(error.message, 'warning'); }
});
$('sound-test').addEventListener('click', () => alarm.test().catch(error => toast(error.message, 'warning')));
$('calibration-form').addEventListener('submit', event => {
  event.preventDefault();
  const value = Number($('sensor-height').value);
  if (!Number.isFinite(value) || value <= 0 || value > 100000) { toast('Isi tinggi sensor dengan angka positif yang sesuai pemasangan.', 'warning'); return; }
  localHeight = value;
  try { localStorage.setItem('siaga.sensorHeight', JSON.stringify(value)); } catch {}
  render(); toast('Kalibrasi tersimpan untuk browser ini. Status peringatan tetap mengikuti alat.');
});
$('calibration-reset').addEventListener('click', () => {
  localHeight = null;
  try { localStorage.removeItem('siaga.sensorHeight'); } catch {}
  $('sensor-height').value = height() ?? ''; render(); toast('Kalibrasi browser direset.');
});
$('export-recent').addEventListener('click', () => {
  if (!history.length) { toast('Belum ada data untuk diunduh.'); return; }
  const rows = [['Waktu diterima', height() === null ? 'Jarak sensor (cm)' : 'Tinggi air (cm)', 'Status', 'Pompa', 'Paket'],
    ...history.map(record => [record.receivedAt, measurement(record) ?? '', labels[record.status], record.pump, record.seq])];
  const csv = '\ufeff' + rows.map(row => row.map(value => `"${String(value).replaceAll('"', '""')}"`).join(',')).join('\r\n');
  const url = URL.createObjectURL(new Blob([csv], { type: 'text/csv;charset=utf-8' }));
  const link = document.createElement('a'); link.href = url; link.download = `siaga-${config.demo ? 'demo-' : ''}${new Date().toISOString().slice(0, 10)}.csv`; link.click();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
});
async function loadLogs() {
  $('refresh-logs').disabled = true;
  try {
    const response = await fetch('/api/logs');
    if (!response.ok) throw new Error('Daftar log belum dapat dimuat.');
    const logs = await response.json();
    const list = document.createDocumentFragment();
    for (const log of logs) {
      const row = document.createElement('div'); row.className = 'log-row';
      const title = document.createElement('span'); title.textContent = `${log.name.replace('.jsonl', '')} · ${(log.bytes / 1024).toFixed(1)} KB`;
      const links = document.createElement('span'); links.className = 'log-links';
      for (const format of ['csv', 'jsonl']) {
        const link = document.createElement('a'); link.textContent = format.toUpperCase();
        link.href = `/api/logs/${encodeURIComponent(log.name)}${format === 'csv' ? '?format=csv' : ''}`;
        link.setAttribute('download', ''); links.append(link);
      }
      row.append(title, links); list.append(row);
    }
    if (!logs.length) { const empty = document.createElement('p'); empty.textContent = 'Belum ada log tersimpan.'; list.append(empty); }
    $('log-list').replaceChildren(list);
  } catch (error) { toast(error.message, 'warning'); }
  finally { $('refresh-logs').disabled = false; }
}
$('refresh-logs').addEventListener('click', loadLogs);
let demoReady = false;
async function setupDemo() {
  if (demoReady) return;
  demoReady = true;
  try {
    const response = await fetch('/api/demo/session');
    if (!response.ok) return;
    demoToken = (await response.json()).token;
    $('demo-controls').hidden = false;
  } catch { demoReady = false; }
}
for (const button of document.querySelectorAll('[data-scenario]')) button.addEventListener('click', async () => {
  try {
    const response = await fetch('/api/demo/scenario', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Demo-Token': demoToken }, body: JSON.stringify({ scenario: button.dataset.scenario }) });
    if (!response.ok) throw new Error('Kontrol demo tidak tersedia. Muat ulang halaman.');
    $('demo-state').textContent = button.textContent;
    toast(`Demo: ${button.textContent.toLowerCase()}.`);
  } catch (error) { toast(error.message, 'warning'); }
});
function tick() {
  $('clock').textContent = new Date().toLocaleTimeString('id-ID', { hour12: false });
  updateConnection();
}
setInterval(tick, 1000);
document.addEventListener('visibilitychange', () => { if (!document.hidden) { tick(); chart.draw(); } });
render(); tick();
