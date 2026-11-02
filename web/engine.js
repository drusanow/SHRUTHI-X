// Emulator engines. Runs inside a Web Worker (started from this same inline
// script as a blob) or, if workers are blocked, on the page's main thread.

function createLiveEngine(post) {
  let synth = null, running = false, simAhead = 0, lastWall = 0;
  let speedSim = 0, speedWall = 0, lastLeds = -1, lastKey = '', lastFilter = -1;
  const SLICE = F_CPU * 0.01;               // 10ms of emulated time per slice
  const yieldTime = typeof window === 'undefined' ? 0 : 2;   // let the page breathe
  function loop() {
    if (!running) return;
    const now = performance.now();
    simAhead -= (now - lastWall) / 1000; lastWall = now;
    if (simAhead < -0.25) simAhead = -0.25;
    if (simAhead > 0.08) { setTimeout(loop, 4); return; }
    const t0 = performance.now();
    synth.run(SLICE);
    speedSim += SLICE / F_CPU; speedWall += (performance.now() - t0) / 1000;
    simAhead += SLICE / F_CPU;
    if (speedSim >= 0.5) { post({ type: 'speed', ratio: speedSim / speedWall }); speedSim = speedWall = 0; }
    if (synth.audio.length) {
      const a = Uint8Array.from(synth.audio); synth.audio.length = 0;
      const c = Uint8Array.from(synth.controls); synth.controls.length = 0;
      post({ type: 'audio', samples: a, controls: c, rate: SAMPLE_RATE }, [a.buffer, c.buffer]);
    }
    if (synth.lcd.dirty) {
      synth.lcd.dirty = false;
      const key = synth.lcd.ddram.join(',') + '|' + synth.lcd.cgram.join(',');
      if (key !== lastKey) { lastKey = key; post({ type: 'lcd', ddram: synth.lcd.ddram.slice(), cgram: synth.lcd.cgram.slice() }); }
    }
    if (synth.leds !== lastLeds) { lastLeds = synth.leds; post({ type: 'leds', value: synth.leds }); }
    if (synth.filterByte !== lastFilter) { lastFilter = synth.filterByte; post({ type: 'filter', value: synth.filterByte }); }
    setTimeout(loop, yieldTime);
  }
  function handle(m) {
    try {
      if (m.type === 'boot') {
        synth = new Shruthi(avr8js, parseHex(m.hex), { fastTimers: !!m.fastTimers });
        synth.capture = true; running = true; simAhead = 0; lastWall = performance.now();
        lastLeds = -1; lastKey = ''; lastFilter = -1;
        loop();
      } else if (!synth) {
        return;
      } else if (m.type === 'switches') synth.switchByte = m.byte;
      else if (m.type === 'encoder') synth.encoder(m.dir);
      else if (m.type === 'click') synth.portB.setPin(2, !m.down);
      else if (m.type === 'pot') synth.adc.channelValues[m.index] = m.volts;
      else if (m.type === 'midi') synth.midi(m.bytes);
      else if (m.type === 'pause') running = false;
      else if (m.type === 'resume') { if (!running) { running = true; lastWall = performance.now(); simAhead = 0; loop(); } }
      else if (m.type === 'getPatch') post({ type: 'patch', bytes: synth.cpu.data.slice(m.addr, m.addr + m.length) });
      else if (m.type === 'render') {
        // Offline render: run as fast as possible through a list of
        // [seconds, midi bytes] events, then hand back the whole capture.
        const wasRunning = running; running = false;
        synth.audio.length = 0; synth.controls.length = 0;
        const start = synth.cpu.cycles;
        for (const [at, bytes] of m.events) {
          const target = start + Math.round(at * F_CPU);
          if (target > synth.cpu.cycles) synth.run(target - synth.cpu.cycles);
          synth.midi(bytes);
        }
        const end = start + Math.round(m.seconds * F_CPU);
        if (end > synth.cpu.cycles) synth.run(end - synth.cpu.cycles);
        const a = Uint8Array.from(synth.audio); synth.audio.length = 0;
        const c = Uint8Array.from(synth.controls); synth.controls.length = 0;
        post({ type: 'rendered', samples: a, controls: c }, [a.buffer, c.buffer]);
        if (wasRunning) { running = true; lastWall = performance.now(); simAhead = 0; loop(); }
      }
    } catch (err) {
      post({ type: 'error', message: String((err && err.message) || err) });
    }
  }
  post({ type: 'ready' });
  return handle;
}

// Offline A/B: the same patch on the main build (stock 39kHz PWM) and on the
// fast-PWM build, then the analog model of each. Yields between chunks.
function createAbEngine(post) {
  const pause = () => new Promise((r) => setTimeout(r, 0));
  async function capture(hex, patch, patchAddr, note, seconds, progress) {
    const s = new Shruthi(avr8js, parseHex(hex));
    const chunk = F_CPU * 0.05;
    for (let t = 0; t < 1.2; t += 0.05) { s.run(chunk); progress(0.05); await pause(); }
    s.cpu.data.set(patch, patchAddr);
    s.midi([0x90, note, 100]);
    for (let t = 0; t < 0.3; t += 0.05) { s.run(chunk); progress(0.05); await pause(); }
    s.capture = true;
    for (let t = 0; t < seconds; t += 0.05) { s.run(chunk); progress(0.05); await pause(); }
    return Uint8Array.from(s.audio);
  }
  async function run(m) {
    const { mainHex, newHex, patch, patchAddr, note, cutoffHz, seconds } = m;
    const total = 2 * (1.5 + seconds) + 2;
    let done = 0;
    const progress = (d) => { done += d; post({ type: 'progress', value: Math.min(0.99, done / total) }); };
    const streams = {
      stock: await capture(mainHex, patch, patchAddr, note, seconds, progress),
      fast: await capture(newHex, patch, patchAddr, note, seconds, progress),
    };
    const result = {};
    for (const [key, mode] of [['stock', 'phase'], ['fast', 'fast']]) {
      const r = renderAnalog(streams[key], mode, { cutoffHz });
      const n = 16384;
      const spec = spectrum(r.grid.subarray(r.grid.length - n), n);
      const clean = cleanResample(r.grid, r.gridRate);
      result[key] = { spec, specRate: r.gridRate, clean: clean.data, cleanRate: clean.rate, sampler: r.sampler, samplerRate: r.samplerRate };
      progress(1); await pause();
    }
    post({ type: 'result', result }, [
      result.stock.clean.buffer, result.stock.sampler.buffer, result.fast.clean.buffer, result.fast.sampler.buffer]);
  }
  post({ type: 'ready' });
  return (m) => run(m).catch((err) => post({ type: 'error', message: String((err && err.message) || err) }));
}

if (typeof WorkerGlobalScope !== 'undefined' && self instanceof WorkerGlobalScope) {
  const post = (m, transfer) => self.postMessage(m, transfer || []);
  const handle = self.name === 'ab' ? createAbEngine(post) : createLiveEngine(post);
  self.onmessage = (e) => handle(e.data);
}
