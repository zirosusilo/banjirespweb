export class Alarm {
  constructor() {
    this.context = null;
    this.enabled = false;
    this.timer = null;
    this.status = null;
    this.mutedUntil = 0;
    this.active = new Set();
  }
  async enable() {
    const Audio = window.AudioContext || window.webkitAudioContext;
    if (!Audio) throw new Error('Browser ini tidak mendukung alarm suara.');
    this.context ||= new Audio();
    await this.context.resume();
    if (this.context.state !== 'running') throw new Error('Suara belum diizinkan browser.');
    this.enabled = true;
    this.play();
  }
  stopTones() {
    for (const oscillator of this.active) { try { oscillator.stop(); } catch {} }
    this.active.clear();
  }
  disable() { this.enabled = false; this.stopTones(); }
  tone(frequency, offset, duration) {
    if (!this.context || this.context.state !== 'running') return;
    const oscillator = this.context.createOscillator();
    const gain = this.context.createGain();
    const start = this.context.currentTime + offset;
    oscillator.type = 'sine';
    oscillator.frequency.setValueAtTime(frequency, start);
    gain.gain.setValueAtTime(0, start);
    gain.gain.linearRampToValueAtTime(0.16, start + 0.025);
    gain.gain.setValueAtTime(0.16, start + duration - 0.03);
    gain.gain.linearRampToValueAtTime(0, start + duration);
    oscillator.connect(gain).connect(this.context.destination);
    this.active.add(oscillator);
    oscillator.onended = () => { this.active.delete(oscillator); oscillator.disconnect(); gain.disconnect(); };
    oscillator.start(start);
    oscillator.stop(start + duration);
  }
  play(test = false) {
    if ((!this.enabled && !test) || (!test && Date.now() < this.mutedUntil)) return;
    if (test || this.status === 'WASPADA') { this.tone(660, 0, 0.25); this.tone(660, 0.4, 0.25); }
    else if (this.status === 'BAHAYA') {
      for (let i = 0; i < 4; i++) this.tone(i % 2 ? 880 : 660, i * 0.22, 0.2);
    }
  }
  update(status) {
    if (status === this.status) return;
    this.status = status;
    clearInterval(this.timer);
    this.stopTones();
    if (status === 'WASPADA' || status === 'BAHAYA') {
      this.play();
      this.timer = setInterval(() => this.play(), status === 'BAHAYA' ? 3000 : 10000);
    }
  }
  async test() {
    const Audio = window.AudioContext || window.webkitAudioContext;
    if (!Audio) throw new Error('Browser ini tidak mendukung suara.');
    this.context ||= new Audio();
    await this.context.resume();
    this.play(true);
  }
}
