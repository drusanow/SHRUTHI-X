// Modulation matrix checks on the real firmware (emulator core, fast timers).
import fs from 'fs';
const src = fs.readFileSync('avr8js.iife.js','utf8') + '\n' + fs.readFileSync('shruthi-core.js','utf8').replace(/^export /gm,'') + '\nglobalThis.__x={Shruthi,parseHex,avr8js};';
(0, eval)(src);
const { Shruthi, parseHex, avr8js } = globalThis.__x;
const hex = fs.readFileSync('fw_bass.hex','utf8');
const F = 20e6;
const nrpn = (o, v) => { v &= 0xff; const m = [0xb0, 99, 0, 0xb0, 98, o]; if (v > 127) m.push(0xb0, 6, 1); m.push(0xb0, 38, v & 0x7f); return m; };
function boot(sets) {
  const s = new Shruthi(avr8js, parseHex(hex), { fastTimers: true });
  s.run(F * 0.5);
  s.midi(sets.flatMap(([o, v]) => nrpn(o, v)));
  s.run(F * 0.3);
  s.capture = true;
  return s;
}
const SLOT = (i, src, dst, amt) => [[44 + 3 * i, src], [45 + 3 * i, dst], [46 + 3 * i, amt]];
const CLEAR = [0, 1, 2, 3, 4, 5, 6, 7].flatMap((i) => SLOT(i, 0, 0, 0));
// controls are [cutoff, res, vca] at 1 kHz
const ctl = (s, k) => s.controls.filter((_, i) => i % 3 === k);

// a) square LFO 1 -> cutoff
{ const s = boot([...CLEAR, [37, 90], [38, 2], ...SLOT(0, 0, 14, 40)]);
  s.midi([0x90, 40, 100]); s.run(F * 1.0);
  const c = ctl(s, 0).slice(200); console.log('a) LFO1(square)->cutoff: cutoff CV min/max', Math.min(...c), Math.max(...c)); }
// b) velocity -> VCA (depth 63)
for (const vel of [127, 30]) { const s = boot([...CLEAR, ...SLOT(0, 4, 18, 63), [27, 127]]);
  s.midi([0x90, 40, vel]); s.run(F * 0.6);
  const v = ctl(s, 2); console.log(`b) velocity ${vel} -> VCA: CV`, v[v.length - 1]); }
// c) wheel -> pitch 1 (+63): measure fundamental of a single saw
function f0(a) { // zero-crossing rate on the DC-removed signal
  const m = a.reduce((x, y) => x + y, 0) / a.length; let z = 0;
  for (let i = 1; i < a.length; i++) if ((a[i - 1] - m) < 0 && (a[i] - m) >= 0) z++;
  return z / (a.length / 39215.7);
}
for (const wheel of [0, 127]) { const s = boot([...CLEAR, [5, 0], [15, 0], [10, 0], ...SLOT(0, 6, 2, 63), [20, 127]]);
  s.midi([0xb0, 1, wheel, 0x90, 36, 100]); s.run(F * 0.6);
  const a = Array.from(s.audio.slice(-15000)); console.log(`c) wheel ${wheel} -> pitch 1: f0 ~ ${f0(a).toFixed(1)} Hz`); }
// d) LFO 2 (saw up, slow) -> param 1 on the vocal wavetable: timbre moves
{ const s = boot([...CLEAR, [0, 15], [1, 0], [5, 0], [15, 0], [10, 0], [39, 40], [40, 4], ...SLOT(0, 1, 6, 63), [20, 127]]);
  s.midi([0x90, 48, 100]); s.run(F * 1.5);
  const a = Array.from(s.audio); const seg = 3922; const cents = [];
  for (let i = 0; i + seg <= a.length; i += seg) { let d = 0; for (let j = i + 1; j < i + seg; j++) d += Math.abs(a[j] - a[j - 1]); cents.push(Math.round(d / seg * 10) / 10); }
  console.log('d) LFO2 -> wavetable scan: brightness per 100 ms', cents.join(' ')); }
