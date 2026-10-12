import { renderAnalog, cleanResample, spectrum } from './pwm-model.js';
import fs from 'fs';
const samples = new Uint8Array(fs.readFileSync('cap.raw')).slice(0, 39215 / 4 | 0);
for (const cutoff of [20000, 8000]) {
  const res = {};
  for (const mode of ['phase', 'fast']) {
    const t0 = Date.now();
    const r = renderAnalog(samples, mode, { cutoffHz: cutoff });
    const sp = spectrum(r.grid, 16384);  // 625kHz grid -> 38Hz bins
    const binHz = r.gridRate / 16384;
    const band = (lo, hi) => { let m = -999; for (let i = Math.floor(lo / binHz); i < hi / binHz; i++) m = Math.max(m, sp[i]); return m; };
    const clean = cleanResample(r.grid, r.gridRate);
    res[mode] = { ms: Date.now() - t0, inband: band(20, 20000).toFixed(1), c39: band(38000, 40500).toFixed(1), c78: band(77000, 79500).toFixed(1), clean, sampler: r.sampler };
    console.log(cutoff, mode, 'render ms', res[mode].ms, 'peak in-band', res[mode].inband, 'dB  near 39k', res[mode].c39, ' near 78k', res[mode].c78);
  }
  // In-band difference between the two clean outputs.
  const a = res.phase.clean.data, b = res.fast.clean.data; let e = 0, p = 0;
  for (let i = 500; i < a.length; i++) { e += (a[i] - b[i]) ** 2; p += a[i] ** 2; }
  console.log('  clean in-band difference', (10 * Math.log10(e / p)).toFixed(1), 'dB re signal');
  // Sampler without AA: energy above... compute spectrum and report alias tone level near 5kHz for phase.
  for (const mode of ['phase', 'fast']) {
    const s = res[mode].sampler; const sp = spectrum(s, 8192); const binHz = 44100 / 8192;
    let m = -999, f = 0; for (let i = Math.floor(4500 / binHz); i < 5600 / binHz; i++) if (sp[i] > m) { m = sp[i]; f = i * binHz; }
    console.log('  sampler(no AA)', mode, 'strongest 4.5-5.6kHz component', m.toFixed(1), 'dB at', f.toFixed(0), 'Hz');
  }
}
