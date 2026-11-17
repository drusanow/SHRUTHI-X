// Plays every factory preset through the page's real voice (wasm firmware +
// analog stand-in, bass-voice.js) and reports levels; writes a WAV tour.
import fs from 'fs';
const src = fs.readFileSync(new URL('./bass-voice.js', import.meta.url), 'utf8');
const { BassVoice, bassEngineFactory } = new Function(src + '\nreturn { BassVoice, bassEngineFactory };')();
const presets = JSON.parse(fs.readFileSync(new URL('./presets.json', import.meta.url)));
const f = bassEngineFactory(fs.readFileSync(new URL('./bass_engine.wasm', import.meta.url)));
const SR = 48000;
const v = new BassVoice(f.make, SR, null);
const buf = new Float32Array(128);
const tour = [];
function run(sec) { const out = []; for (let n = 0; n < sec * SR / 128; n++) { v.process(buf); for (const x of buf) out.push(x); } return out; }
run(2);  // splash
const note = { B: 36, L: 60, P: 60, D: 36, '': 48 };
console.log('preset      | peak  rms(on)  clip%  rms(tail 1s after)  ');
for (let i = 0; i < presets.length; i++) {
  const p = presets[i];
  v.midi([0xc0, i]);
  run(0.05);
  const n = note[p.cat];
  v.midi([0x90, n, 100]);
  const on = run(p.cat === 'D' ? 0.4 : 1.2);
  v.midi([0x80, n, 0]);
  const off = run(1.5);
  const all = on.concat(off);
  let pk = 0; for (const x of all) pk = Math.max(pk, Math.abs(x));
  const rms = (a) => Math.sqrt(a.reduce((s, x) => s + x * x, 0) / a.length);
  const clip = all.filter((x) => Math.abs(x) > 0.98).length / all.length * 100;
  console.log(`${p.name.padEnd(11)} | ${pk.toFixed(2)}  ${rms(on).toFixed(3)}   ${clip.toFixed(1).padStart(4)}   ${rms(off.slice(SR * 1, SR * 1.5)).toFixed(4)}   lcd: ${JSON.stringify(v.ui(true).lcd.slice(17, 33))}`);
  for (const x of all) tour.push(x);
}
// 16-bit mono WAV
const N = tour.length, b = Buffer.alloc(44 + N * 2);
b.write('RIFF', 0); b.writeUInt32LE(36 + N * 2, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
b.writeUInt32LE(SR, 24); b.writeUInt32LE(SR * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write('data', 36); b.writeUInt32LE(N * 2, 40);
for (let i = 0; i < N; i++) b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(tour[i] * 32767))), 44 + i * 2);
fs.writeFileSync(process.argv[2] || 'preset_tour.wav', b);
