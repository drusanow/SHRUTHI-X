// Headless check of the real-time page (shruthi-bass.html): engine on the
// audio thread, panel round trips, patch loading, and a recording of the
// actual audio output analysed for gaps. NOWORKLET=1 tests the page-thread
// fallback, NOWASM=1 the JS engine (as if WebAssembly were blocked).
import { createRequire } from 'module';
// Prefer a preinstalled Playwright (PLAYWRIGHT_MODULE) over the local one.
const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT_MODULE || 'playwright');
import http from 'http'; import fs from 'fs';
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bass.html', 'utf8') + '</body></html>');
const server = http.createServer((req, res) => { res.writeHead(200, { 'content-type': 'text/html' }); fs.createReadStream('page.html').pipe(res); }).listen(8767);
const exe = process.env.PW_CHROMIUM;
const browser = await chromium.launch({ ...(exe ? { executablePath: exe } : {}), args: ['--autoplay-policy=no-user-gesture-required'] });
const page = await browser.newPage({ viewport: { width: Number(process.env.W || 1280), height: 1400 }, colorScheme: process.env.SCHEME || 'light' });
await page.route('https://fonts.googleapis.com/**', (r) => r.fulfill({ body: '', contentType: 'text/css' }));
if (process.env.NOWORKLET) await page.addInitScript(() => { Object.defineProperty(BaseAudioContext.prototype, 'audioWorklet', { get() { return undefined; } }); });
if (process.env.NOWASM) await page.addInitScript(() => { WebAssembly.Module = function () { throw new Error('CSP: wasm blocked'); }; });
// Tap the output: everything connected to the destination also feeds a recorder worklet.
await page.addInitScript(() => {
  const orig = AudioNode.prototype.connect;
  window.__rec = []; window.__recRate = 0;
  AudioNode.prototype.connect = function (dst, ...rest) {
    const r = orig.call(this, dst, ...rest);
    if (dst instanceof AudioDestinationNode && !this.__tapped && this.context.createScriptProcessor && !(this instanceof GainNode)) {
      this.__tapped = true;
      const sp = this.context.createScriptProcessor(4096, 1, 1); window.__recRate = this.context.sampleRate;
      sp.onaudioprocess = (e) => { if (window.__recOn) window.__rec.push(Float32Array.from(e.inputBuffer.getChannelData(0))); };
      orig.call(this, sp); orig.call(sp, this.context.destination);
    }
    return r;
  };
});
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
await page.goto('http://localhost:8767/');
await page.waitForTimeout(450);
await page.locator('#lcd').screenshot({ path: 'rt_splash.png' });
await page.waitForTimeout(1300);
await page.locator('#lcd').screenshot({ path: 'rt_splash2.png' });
const knobs = () => page.evaluate(() => [0, 1, 2, 3].map((i) => document.getElementById(`pot${i}-name`).textContent + '=' + document.getElementById(`pot${i}-out`).textContent).join(' '));
await page.waitForTimeout(800);
console.log('before sound, LCD:', JSON.stringify(await page.evaluate(() => window.__bassLcd)));
await page.click('#sw-filter'); await page.waitForTimeout(150);
await page.locator('#lcd').screenshot({ path: 'rt_bigname.png' });
await page.waitForTimeout(600);
console.log('filter page (page-thread engine):', await knobs());
await page.click('#btn-sound');
await page.waitForTimeout(500);
console.log('engine chip:', await page.textContent('#chip-engine'), '| engine:', await page.evaluate(() => window.__bassKind()));
await page.click('#sw-osc'); await page.waitForTimeout(700);
console.log('osc page (audio-thread engine):', await knobs());
await page.click('.presets button:has(b:text-is("Reese"))');
await page.waitForTimeout(600);
await page.evaluate(() => { window.__recOn = true; });
await page.keyboard.down('a'); await page.waitForTimeout(1500); await page.keyboard.up('a');
await page.waitForTimeout(300);
await page.click('#btn-render'); await page.waitForTimeout(4600);
await page.evaluate(() => { window.__recOn = false; });
console.log('audio chip:', await page.textContent('#chip-audio'), ' flt:', await page.textContent('#flt-mode'));
// Pot: move knob 1 on the osc page (shape) and read the LCD back.
await page.fill('#pot0', '120'); await page.dispatchEvent('#pot0', 'input'); await page.waitForTimeout(400);
console.log('after pot0=120:', await knobs());
// Long press = init patch.
await page.dispatchEvent('#enc-c', 'pointerdown'); await page.waitForTimeout(1000); await page.dispatchEvent('#enc-c', 'pointerup'); await page.waitForTimeout(400);
console.log('after long press:', await knobs());
const stats = await page.evaluate(() => {
  const all = window.__rec.flatMap((b) => Array.from(b));
  // Gaps: >= 64 exact zeros straight after audible sound (a dropout, not a
  // release fading out through denormals).
  let gaps = 0, run = 0, peak = 0, sounding = false, rms = 0, where = [], k = 0;
  for (const v of all) { const a = Math.abs(v); peak = Math.max(peak, a); rms += v * v; if (a > 0.01) sounding = true; if (v === 0) run++; else { const before = run ? Math.abs(all[k - run - 1] || 0) : 0; if (sounding && run >= 64 && before > 1e-4) { gaps++; where.push([((k - run) / window.__recRate).toFixed(3), run, Array.from(all.slice(k - run - 4, k - run)).map((x) => x.toExponential(2)), Array.from(all.slice(k, k + 4)).map((x) => x.toExponential(2))]); } run = 0; } k++; }
  return { seconds: (all.length / window.__recRate).toFixed(2), peak: peak.toFixed(3), rms: Math.sqrt(rms / all.length).toFixed(3), gaps, where, rate: window.__recRate, blocks: window.__rec.length };
});
console.log('recorded output:', JSON.stringify(stats));
await page.screenshot({ path: process.env.SHOT || 'rt.png', fullPage: true });
console.log('errors:', errors.length ? errors : 'none');
await browser.close(); server.close();
