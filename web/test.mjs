import * as avr from 'avr8js';
import { Shruthi, parseHex, SAMPLE_RATE } from './shruthi-core.js';
import fs from 'fs';
const hex = fs.readFileSync(process.argv[2], 'utf8');
const s = new Shruthi(avr, parseHex(hex));
const show = (t) => { const [a, b] = s.lcdLines(); console.log(t, '|' + String.fromCharCode(...a.map(c => c < 32 ? 63 : c)) + '|' + String.fromCharCode(...b.map(c => c < 32 ? 63 : c)) + '|'); };
let t0 = Date.now();
s.run(20e6 * 1.0); show('1.0s'); console.log('speed x realtime', (1.0 / ((Date.now() - t0) / 1000)).toFixed(2));
// NRPN: osc1 shape morph (44), param 100; then note on.
const nrpn = (off, v) => [0xb0, 99, 0, 0xb0, 98, off, 0xb0, 38, v];
s.midi([...nrpn(0, 44), ...nrpn(1, 100), ...nrpn(4, 0), ...nrpn(9, 0), ...nrpn(10, 0), ...nrpn(8, 0), 0x90, 40, 100]);
s.run(20e6 * 0.3); show('1.3s');
s.capture = true; t0 = Date.now(); s.run(20e6 * 1.0); s.capture = false;
console.log('speed x realtime', (1.0 / ((Date.now() - t0) / 1000)).toFixed(2), 'samples', s.audio.length);
const a = s.audio; let mn = 255, mx = 0; for (const v of a) { mn = Math.min(mn, v); mx = Math.max(mx, v); }
console.log('audio min/max', mn, mx, 'first', a.slice(0, 20).join(','));
fs.writeFileSync('cap.raw', Buffer.from(a));
// Press the first switch (bit 0x20) for 50ms to change page, then check LCD.
s.switchByte = 0xff & ~0x20; s.run(20e6 * 0.05); s.switchByte = 0xff; s.run(20e6 * 0.3); show('after SW1');
s.encoder(1); s.run(20e6 * 0.2); show('after enc+1');
