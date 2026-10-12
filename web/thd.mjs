import { renderAnalog, cleanResample, spectrum } from './pwm-model.js';
const SR = 20e6 / 510;
for (const f0 of [1000, 3000, 6000]) {
  // choose f0 on an FFT bin of the 48077Hz clean output for a clean measurement
  const n = 16384, cleanRate = 20e6 / 32 / 13;
  const f = Math.round(f0 / cleanRate * n) * cleanRate / n;
  const len = Math.ceil((n * 13 * 32 + 20000) / 510);
  const s = new Uint8Array(len);
  for (let i = 0; i < len; i++) s[i] = Math.max(0, Math.min(255, Math.round(127.5 + 120 * Math.sin(2 * Math.PI * f * i / SR))));
  const line = [];
  for (const mode of ['phase', 'fast']) {
    const r = renderAnalog(s, mode, { cutoffHz: 20000 });
    const c = cleanResample(r.grid, r.gridRate);
    const sp = spectrum(c.data.subarray(c.data.length - n), n);
    const b = Math.round(f / cleanRate * n);
    const fund = Math.max(sp[b - 1], sp[b], sp[b + 1]);
    let h = []; for (let k = 2; k <= 5; k++) { const bk = b * k; if (bk < n / 2 - 2) h.push((Math.max(sp[bk - 1], sp[bk], sp[bk + 1]) - fund).toFixed(1)); }
    // noise+distortion floor: max of all bins away from fundamental, below 20k
    let m = -999; for (let i = 5; i < 20000 / cleanRate * n; i++) if (Math.abs(i - b) > 4) m = Math.max(m, sp[i]);
    line.push(`${mode}: H2..H5 ${h.join(' ')} dBc, worst spur ${(m - fund).toFixed(1)} dBc`);
  }
  console.log(f.toFixed(0), 'Hz |', line.join(' || '));
}
