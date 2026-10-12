import * as avr from 'avr8js';
import { Shruthi, parseHex } from './shruthi-core.js';
import { renderAnalog, cleanResample, spectrum } from './pwm-model.js';
import fs from 'fs';
const nrpn = (off, v) => [0xb0, 99, 0, 0xb0, 98, off, 0xb0, 38, v];
function capture(hexfile, setup, note, secs) {
  const s = new Shruthi(avr, parseHex(fs.readFileSync(hexfile, 'utf8')));
  s.run(20e6 * 1.0);
  s.midi([...setup.flatMap(([o, v]) => nrpn(o, v)), 0x90, note, 100]);
  s.run(20e6 * 0.4);
  s.capture = true; s.run(20e6 * secs); s.capture = false;
  return Uint8Array.from(s.audio);
}
const setup = [[0, 47], [1, 0], [4, 0], [9, 0], [10, 0], [8, 0]];   // sinfld p=0 (near-sine)
for (const note of [57, 81]) {
  const ph = capture('../fw/phase.hex', setup, note, 0.5), fa = capture('../fw/fast.hex', setup, note, 0.5);
  // Firmware correction check: fast stream should equal hb-corrected phase stream delayed by one sample.
  const hb = (v) => (v * (255 - v)) >> 8;
  let mism = 0, best = null;
  for (let off = -3; off <= 3; off++) {
    let m = 0; for (let i = 10; i < ph.length - 10; i++) {
      const c = ph[i]; const d = Math.trunc(((hb(ph[i - 1]) - hb(ph[i + 1])) * 32) / 256);
      const corr = Math.max(0, Math.min(255, c + (((hb(ph[i - 1]) - hb(ph[i + 1])) << 24 >> 24) * 32 >> 8)));
      if (fa[i + off] !== corr) m++;
    }
    if (best === null || m < best[1]) best = [off, m];
  }
  console.log('note', note, 'fast-vs-expected mismatches (best offset)', best, 'of', ph.length);
  const out = {};
  for (const [mode, st] of [['phase', ph], ['fast', fa]]) {
    const r = renderAnalog(st, mode, { cutoffHz: 20000 });
    const c = cleanResample(r.grid, r.gridRate);
    const n = 8192; const sp = spectrum(c.data.subarray(c.data.length - n), n); const bin = c.rate / n;
    let fund = -999, fb = 0; for (let i = 3; i < n / 2; i++) if (sp[i] > fund) { fund = sp[i]; fb = i; }
    const h = [2, 3].map(k => { const b = Math.round(fb * k); return (Math.max(sp[b - 1], sp[b], sp[b + 1]) - fund).toFixed(1); });
    const g = spectrum(r.grid.subarray(r.grid.length - 16384), 16384); const gb = r.gridRate / 16384;
    const peak = (lo, hi) => { let m = -999; for (let i = Math.floor(lo / gb); i < hi / gb; i++) m = Math.max(m, g[i]); return m; };
    out[mode] = `f0 ${(fb * bin).toFixed(0)}Hz H2 ${h[0]} H3 ${h[1]} dBc | 30-50k ${(peak(30000, 50000) - fund).toFixed(1)} dBc, 70-90k ${(peak(70000, 90000) - fund).toFixed(1)} dBc`;
  }
  console.log('  phase:', out.phase); console.log('  fast :', out.fast);
}
