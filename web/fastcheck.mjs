// The fast timer mode must leave the firmware's behaviour unchanged: compare
// audio output, control voltages and LCD against avr8js's exact timers.
import fs from 'fs';
const src = fs.readFileSync('avr8js.iife.js','utf8') + '\n' + fs.readFileSync('shruthi-core.js','utf8').replace(/^export /gm,'') + '\nglobalThis.__x={Shruthi,parseHex,avr8js};';
(0, eval)(src);
const { Shruthi, parseHex, avr8js } = globalThis.__x;
const hex = fs.readFileSync('fw_bass.hex','utf8');
function runIt(fast) {
  const s = new Shruthi(avr8js, parseHex(hex), { fastTimers: fast });
  s.run(20e6 * 0.6);
  s.switchByte = 0xff & ~0x08; s.run(20e6 * 0.1); s.switchByte = 0xff; s.run(20e6 * 0.6);
  s.midi([0x90, 40, 100]); s.capture = true; s.run(20e6 * 0.5);
  const a = Uint8Array.from(s.audio);
  const lcd = String.fromCharCode(...s.lcd.ddram.slice(0, 16)) + '|' + String.fromCharCode(...s.lcd.ddram.slice(64, 80));
  return { a, lcd, ctl: s.controls.slice(-3) };
}
const x = runIt(false), y = runIt(true);
console.log('lcd exact:', x.lcd); console.log('lcd fast :', y.lcd);
console.log('controls', x.ctl.join(','), '|', y.ctl.join(','));
const rms = (a) => Math.sqrt(a.reduce((s, v) => s + (v - 128) ** 2, 0) / a.length);
console.log('samples', x.a.length, y.a.length, 'rms', rms(x.a).toFixed(1), rms(y.a).toFixed(1));
// best alignment error over small offsets (the two runs may differ by a few samples in phase)
let best = 1e9;
for (let off = -40; off <= 40; off++) { let e = 0, n = 0; for (let i = 2000; i < 12000; i++) { const j = i + off; e += Math.abs(x.a[i] - y.a[j]); n++; } best = Math.min(best, e / n); }
console.log('mean |diff| after alignment:', best.toFixed(2));
