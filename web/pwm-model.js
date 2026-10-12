// Analog model of the Shruthi's oscillator output: the 0/5V PWM pin, a
// 2-pole low-pass (the Polivoks filter in LP mode) and a fixed 1-pole at
// ~20kHz (output stage). The continuous-time system is integrated exactly for
// piecewise-constant input (matrix exponential per CPU cycle count), so pulse
// edges are placed with 1-cycle (50ns) accuracy.

const F_CPU = 20e6;

function matMul(a, b, n, m, p) {      // (n x m) * (m x p)
  const c = new Float64Array(n * p);
  for (let i = 0; i < n; i++) for (let k = 0; k < m; k++) {
    const aik = a[i * m + k];
    if (aik === 0) continue;
    for (let j = 0; j < p; j++) c[i * p + j] += aik * b[k * p + j];
  }
  return c;
}

function expm(M, n) {                  // scaling & squaring + Taylor
  let norm = 0;
  for (let i = 0; i < n * n; i++) norm = Math.max(norm, Math.abs(M[i]));
  let s = Math.max(0, Math.ceil(Math.log2(norm * n)) + 1);
  const scale = 1 / Math.pow(2, s);
  const A = M.map((v) => v * scale);
  let term = new Float64Array(n * n), E = new Float64Array(n * n);
  for (let i = 0; i < n; i++) { term[i * n + i] = 1; E[i * n + i] = 1; }
  for (let k = 1; k < 20; k++) {
    term = matMul(term, A, n, n, n).map((v) => v / k);
    for (let i = 0; i < n * n; i++) E[i] += term[i];
  }
  for (; s > 0; s--) E = matMul(E, E, n, n, n);
  return E;
}

export class PwmOutputModel {
  constructor({ cutoffHz = 12000, q = 0.707, outputPoleHz = 20000 } = {}) {
    const wc = 2 * Math.PI * cutoffHz, wo = 2 * Math.PI * outputPoleHz;
    // States: [lp, lp', out]; input u (volts).
    const A = [0, 1, 0,  -wc * wc, -wc / q, 0,  wo, 0, -wo];
    const B = [0, wc * wc, 0];
    // Augmented 4x4 [[A B],[0 0]] * dt for one CPU cycle.
    const dt = 1 / F_CPU, M = new Float64Array(16);
    for (let i = 0; i < 3; i++) { for (let j = 0; j < 3; j++) M[i * 4 + j] = A[i * 3 + j] * dt; M[i * 4 + 3] = B[i] * dt; }
    const E = expm(M, 4);
    const phi1 = new Float64Array(9), gam1 = new Float64Array(3);
    for (let i = 0; i < 3; i++) { for (let j = 0; j < 3; j++) phi1[i * 3 + j] = E[i * 4 + j]; gam1[i] = E[i * 4 + 3]; }
    // Tables for k = 0..1024 cycles: phi(k) = phi1^k, gam(k) = phi1*gam(k-1) + gam1.
    const K = 1025;
    this.phi = new Float64Array(K * 9); this.gam = new Float64Array(K * 3);
    this.phi[0] = this.phi[4] = this.phi[8] = 1;
    for (let k = 1; k < K; k++) {
      const pp = this.phi.subarray((k - 1) * 9, k * 9), pg = this.gam.subarray((k - 1) * 3, k * 3);
      const np = matMul(phi1, pp, 3, 3, 3);
      this.phi.set(np, k * 9);
      for (let i = 0; i < 3; i++) this.gam[k * 3 + i] = phi1[i * 3] * pg[0] + phi1[i * 3 + 1] * pg[1] + phi1[i * 3 + 2] * pg[2] + gam1[i];
    }
    this.x = new Float64Array(3);
  }

  step(k, u) {                          // advance k cycles with input u
    if (k <= 0) return;
    while (k > 1024) { this.step(1024, u); k -= 1024; }
    const P = this.phi, G = this.gam, o = k * 9, g = k * 3, x = this.x;
    const x0 = x[0], x1 = x[1], x2 = x[2];
    x[0] = P[o] * x0 + P[o + 1] * x1 + P[o + 2] * x2 + G[g] * u;
    x[1] = P[o + 3] * x0 + P[o + 4] * x1 + P[o + 5] * x2 + G[g + 1] * u;
    x[2] = P[o + 6] * x0 + P[o + 7] * x1 + P[o + 8] * x2 + G[g + 2] * u;
  }
}

// Pin waveform of one 510-cycle sample period, as [cycles, level] segments.
//  phase: phase-correct 8-bit (stock): one pulse of 2*v cycles centred in the period.
//  fast:  fast PWM, TOP=254 (new):     two pulses of (v+1) cycles, each 255-cycle period.
export function pinSegments(v, mode) {
  if (mode === 'phase') {
    const hi = 2 * v, lo = (510 - hi) / 2;
    return [[lo, 0], [hi, 5], [510 - hi - lo, 0]];
  }
  const hi = v >= 254 ? 255 : v + 1;
  return [[hi, 5], [255 - hi, 0], [hi, 5], [255 - hi, 0]];
}

// Render a stream of 8-bit samples through the model. Observation clocks:
//  - grid: every `gridCycles` cycles (for spectra / clean resampling)
//  - sampler: point samples at `samplerRate` (an audio input with no
//    anti-alias filter, e.g. a vintage sampler)
export function renderAnalog(samples, mode, opts = {}) {
  const gridCycles = opts.gridCycles || 32;
  const samplerRate = opts.samplerRate || 44100;
  const model = new PwmOutputModel(opts);
  const n = samples.length, totalCycles = n * 510;
  const grid = new Float32Array(Math.floor(totalCycles / gridCycles));
  const nSampler = Math.floor(totalCycles / F_CPU * samplerRate);
  const sampler = new Float32Array(nSampler);
  let t = 0, nextGrid = 0, gi = 0, si = 0;
  let nextSampler = nSampler ? 0 : Infinity;
  if (!grid.length) nextGrid = Infinity;
  for (let s = 0; s < n; s++) {
    for (const [len, u] of pinSegments(samples[s], mode)) {
      let end = t + len;
      while (true) {
        const nextObs = Math.min(nextGrid, nextSampler);
        if (nextObs > end) break;
        model.step(nextObs - t, u);
        t = nextObs;
        if (t === nextGrid) { grid[gi++] = model.x[2]; nextGrid = gi < grid.length ? nextGrid + gridCycles : Infinity; }
        if (t === nextSampler) { sampler[si++] = model.x[2]; nextSampler = si < nSampler ? Math.round(si * F_CPU / samplerRate) : Infinity; }
      }
      model.step(end - t, u);
      t = end;
    }
  }
  return { grid, gridRate: F_CPU / gridCycles, sampler, samplerRate };
}

// Clean path: windowed-sinc anti-alias filter (19kHz) + decimation of the
// grid signal, like a proper audio interface would do.
export function cleanResample(grid, gridRate, factor = 13, cutoff = 19000, taps = 401) {
  const h = new Float32Array(taps), mid = (taps - 1) / 2, fc = cutoff / gridRate;
  let sum = 0;
  for (let i = 0; i < taps; i++) {
    const x = i - mid;
    const sinc = x === 0 ? 2 * fc : Math.sin(2 * Math.PI * fc * x) / (Math.PI * x);
    const w = 0.42 - 0.5 * Math.cos(2 * Math.PI * i / (taps - 1)) + 0.08 * Math.cos(4 * Math.PI * i / (taps - 1));
    h[i] = sinc * w; sum += h[i];
  }
  for (let i = 0; i < taps; i++) h[i] /= sum;
  const out = new Float32Array(Math.floor((grid.length - taps) / factor));
  for (let o = 0; o < out.length; o++) {
    let acc = 0; const base = o * factor;
    for (let i = 0; i < taps; i++) acc += h[i] * grid[base + i];
    out[o] = acc;
  }
  return { data: out, rate: gridRate / factor };
}

// Magnitude spectrum (dB) with a Blackman-Harris window, radix-2 FFT.
export function spectrum(x, n) {
  n = n || (1 << Math.floor(Math.log2(x.length)));
  const re = new Float64Array(n), im = new Float64Array(n);
  let mean = 0; for (let i = 0; i < n; i++) mean += x[i]; mean /= n;
  let wsum = 0;
  for (let i = 0; i < n; i++) {
    const a = 2 * Math.PI * i / (n - 1);
    const w = 0.35875 - 0.48829 * Math.cos(a) + 0.14128 * Math.cos(2 * a) - 0.01168 * Math.cos(3 * a);
    re[i] = (x[i] - mean) * w; wsum += w;
  }
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const ang = -2 * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let j = 0; j < len / 2; j++) {
        const ur = re[i + j], ui = im[i + j];
        const vr = re[i + j + len / 2] * cr - im[i + j + len / 2] * ci;
        const vi = re[i + j + len / 2] * ci + im[i + j + len / 2] * cr;
        re[i + j] = ur + vr; im[i + j] = ui + vi;
        re[i + j + len / 2] = ur - vr; im[i + j + len / 2] = ui - vi;
        const t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
  const out = new Float32Array(n / 2);
  for (let i = 0; i < n / 2; i++) out[i] = 20 * Math.log10((2 * Math.hypot(re[i], im[i])) / wsum + 1e-12);
  return out;
}
