// SHRUTHI X real-time voice: the firmware's own engine and editor
// (firmware/bass, compiled to WebAssembly by host/Makefile, bit-identical to
// the AVR build in the simulator) plus a stand-in for the analog side:
// resampling 39,216 Hz -> output rate, a 2-pole Polivoks-style filter and a
// VCA driven by the firmware's cutoff / resonance / VCA control voltages.
//
// Runs inside an AudioWorklet (bass.src.html builds the module from this
// file), or on the page thread with a ScriptProcessor as a fallback. The
// engine is the wasm build, or its wasm2js translation (bass_engine.js, same
// output) where WebAssembly is blocked. The whole firmware state is the
// engine's linear memory, so it can be snapshotted and moved.

// Engine factory: WebAssembly when allowed, else the JS translation
// (bassEngineJs, defined by bass_engine.js) if it is loaded.
function bassEngineFactory(moduleOrBytes) {
  try {
    const m = moduleOrBytes instanceof WebAssembly.Module ? moduleOrBytes : new WebAssembly.Module(moduleOrBytes);
    new WebAssembly.Instance(m, {});
    return { kind: 'wasm', make: () => new WebAssembly.Instance(m, {}).exports, module: m };
  } catch (err) {
    if (typeof bassEngineJs === 'function') return { kind: 'js', make: () => bassEngineJs({}) };
    throw err;
  }
}

const BASS_RATE = 20e6 / 510;   // Timer2 overflow: 39,215.7 Hz
const BASS_BLOCK = 40;

class BassVoice {
  // makeEngine() returns the exports of a fresh engine instance.
  // eeprom: the firmware's EEPROMs to start from, e.g. kept in localStorage
  // by the page: 2 KB internal (settings, U01-U24), then optionally the
  // 8 KB external 24LC64 (U25-U80).
  constructor(makeEngine, sampleRate, snapshot, eeprom) {
    const e = this.e = makeEngine();
    e.__wasm_call_ctors();
    if (eeprom && eeprom.length >= 2048) new Uint8Array(e.memory.buffer, e.bass_eeprom_data(), 2048).set(eeprom.subarray(0, 2048));
    if (eeprom && eeprom.length === 10240) new Uint8Array(e.memory.buffer, e.bass_ext_eeprom_data(), 8192).set(eeprom.subarray(2048));
    e.bass_init();
    if (snapshot) {
      const mem = new Uint8Array(e.memory.buffer), snap = new Uint8Array(snapshot);
      mem.set(snap.length > mem.length ? snap.subarray(0, mem.length) : snap);
    }
    else for (let i = 0; i < 50; i++) e.bass_render();   // the chip renders while booting too
    this.sr = sampleRate;
    this.step = BASS_RATE / sampleRate;
    this.cur = new Float32Array(BASS_BLOCK + 1);
    this.pos = BASS_BLOCK;          // render a block on the first sample
    this.blocks = 0;
    this.lp = true; this.cutByte = -1; this.resByte = -1; this.vcaTarget = 0;
    this.a1 = 1; this.a2 = 0; this.a3 = 0;
    this.ic1 = 0; this.ic2 = 0; this.dcx = 0; this.dcy = 0; this.vs = 0;
    this.muted = false; this.peak = 0;
    this.events = [];               // [block, bytes] scheduled MIDI (riffs)
    this.lastLcd = ''; this.lastLeds = -1; this.lastLp = null; this.lastEe = -1;
  }
  snapshot() { return this.e.memory.buffer.slice(0); }

  // Panel and MIDI input (the firmware's Panel::DoEvents equivalents).
  midi(bytes) { for (const b of bytes) this.e.bass_midi(b); }
  handle(m) {
    const e = this.e;
    switch (m.t) {
      case 'midi': this.midi(m.bytes); break;
      case 'sw': e.bass_switch(m.i); break;
      case 'pot': e.bass_pot(m.i, m.v); break;
      case 'enc': e.bass_encoder(m.d); break;
      case 'click': e.bass_click(m.long ? 1 : 0); break;
      case 'mute': this.muted = m.on; break;
      case 'riff': {
        const now = this.blocks, perSec = BASS_RATE / BASS_BLOCK;
        this.events = m.events.map(([sec, bytes]) => [now + Math.round(sec * perSec), bytes]);
        break;
      }
    }
  }

  // Renders one firmware block; control voltages are latched per block, as
  // the firmware writes the PWM outputs once per block.
  renderBlock() {
    const e = this.e;
    while (this.events.length && this.events[0][0] <= this.blocks) this.midi(this.events.shift()[1]);
    const p = e.bass_render();
    const s = new Uint8Array(e.memory.buffer, p, BASS_BLOCK);
    const cur = this.cur;
    cur[0] = cur[BASS_BLOCK];
    for (let i = 0; i < BASS_BLOCK; i++) cur[i + 1] = (s[i] - 128) / 128;
    const cut = e.bass_cutoff(), res = e.bass_resonance();
    if (cut !== this.cutByte || res !== this.resByte) this.coeffs(cut, res);
    this.vcaTarget = e.bass_vca() / 255;
    this.lp = !!(e.bass_pvk() & 4);
    this.blocks++;
  }
  coeffs(cutByte, resByte) {
    this.cutByte = cutByte; this.resByte = resByte;
    const fc = Math.min(18000, 16 * Math.pow(2, cutByte / 24.5), this.sr * 0.45);
    const g = Math.tan(Math.PI * fc / this.sr);
    const k = 2 - (resByte / 255) * 1.92;      // damping: 2 (flat) .. 0.08 (screaming)
    this.a1 = 1 / (1 + g * (g + k)); this.a2 = g * this.a1; this.a3 = g * this.a2;
  }
  process(out) {
    const n = out.length, cur = this.cur, step = this.step;
    let { pos, ic1, ic2, dcx, dcy, vs, peak } = this;
    for (let i = 0; i < n; i++) {
      if (pos >= BASS_BLOCK) { this.renderBlock(); pos -= BASS_BLOCK; }
      const j = pos | 0, f = pos - j;
      const x = cur[j] + (cur[j + 1] - cur[j]) * f;
      // DC blocker, then a TPT state-variable filter (2-pole, like the
      // Polivoks) with soft saturation in the band-pass state for grit.
      dcy = x - dcx + 0.9995 * dcy; dcx = x;
      const v3 = dcy - ic2;
      const v1 = this.a1 * ic1 + this.a2 * v3;
      const v2 = ic2 + this.a2 * ic1 + this.a3 * v3;
      ic1 = 2 * v1 - ic1; ic1 = ic1 / (1 + 0.15 * Math.abs(ic1));
      ic2 = 2 * v2 - ic2;
      vs += (this.vcaTarget - vs) * 0.01;
      const y = Math.tanh((this.lp ? v2 : v1 * 1.6) * vs * 0.5);
      out[i] = this.muted ? 0 : y;
      const ay = y < 0 ? -y : y; if (ay > peak) peak = ay;
      pos += step;
    }
    // Flush denormals once a release has faded out.
    if (Math.abs(vs) < 1e-12) vs = 0;
    if (Math.abs(ic1) < 1e-20) ic1 = 0;
    if (Math.abs(ic2) < 1e-20) ic2 = 0;
    if (Math.abs(dcy) < 1e-20) dcy = 0;
    Object.assign(this, { pos, ic1, ic2, dcx, dcy, vs, peak });
  }

  // Panel state for the page (LCD text, LEDs, filter mode) when it changed.
  ui(force) {
    const e = this.e;
    const t = new Uint8Array(e.memory.buffer, e.bass_lcd(), 33);
    let lcd = '';
    for (let i = 0; i < 33; i++) lcd += String.fromCharCode(t[i] || 32);
    const leds = e.bass_leds(), lp = this.lp;
    const m = { t: 'ui', peak: this.peak };
    this.peak = 0;
    if (force || lcd !== this.lastLcd) { m.lcd = lcd; this.lastLcd = lcd; }
    if (force || leds !== this.lastLeds) { m.leds = leds; this.lastLeds = leds; }
    if (force || lp !== this.lastLp) { m.lp = lp; this.lastLp = lp; }
    // The page-name letters are loaded into the LCD's custom characters per
    // page: send them whenever they change.
    const cg = Array.from(new Uint8Array(e.memory.buffer, e.bass_cgram(), 64));
    const cgKey = cg.join(',');
    if (force || cgKey !== this.lastCg) { this.lastCg = cgKey; m.cgram = cg; }
    const ee = e.bass_eeprom_count();
    if (force || ee !== this.lastEe) {
      this.lastEe = ee;
      m.eeprom = Array.from(new Uint8Array(e.memory.buffer, e.bass_eeprom_data(), 2048))
          .concat(Array.from(new Uint8Array(e.memory.buffer, e.bass_ext_eeprom_data(), 8192)));
    }
    return m;
  }
}
