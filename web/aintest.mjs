// Headless check of the emulated audio input: the AudioIn preset passes it
// with no note playing; a patch without an aud slot keeps it gated.
import { createRequire } from 'module';
// Prefer a preinstalled Playwright (PLAYWRIGHT_MODULE) over the local one.
const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT_MODULE || 'playwright');
import http from 'http'; import fs from 'fs';
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bass.html', 'utf8') + '</body></html>');
const server = http.createServer((req, res) => { res.writeHead(200, { 'content-type': 'text/html' }); fs.createReadStream('page.html').pipe(res); }).listen(8772);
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
let fails = 0;
const check = (ok, what) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; };
const level = async (ms) => {
  await page.evaluate(() => { window.__rec = []; window.__recOn = true; });
  await page.waitForTimeout(ms);
  return page.evaluate(() => { window.__recOn = false; const a = window.__rec.flatMap((b) => Array.from(b)); let r = 0; for (const v of a) r += v * v; return Math.sqrt(r / Math.max(1, a.length)); });
};
await page.goto('http://localhost:8772/');
await page.waitForTimeout(2400);
await page.click('[data-ain="beat"]');
await page.click('#btn-sound'); await page.waitForTimeout(700);
await page.click('.presets button:has(b:text-is("AudioIn"))'); await page.waitForTimeout(800);
console.log('LCD:', JSON.stringify(await page.evaluate(() => window.__bassLcd)));
const r1 = await level(2500);
console.log('AudioIn + beat, no keys: rms', r1.toFixed(4));
check(r1 > 0.02, 'audio input heard through the open VCA with no note');
await page.click('.presets button:has(b:text-is("Sub"))'); await page.waitForTimeout(800);
const r2 = await level(1500);
console.log('Sub + beat, no keys: rms', r2.toFixed(4));
check(r2 < r1 * 0.2, 'without an aud slot (no reverb) the input stays behind the closed VCA');
await page.click('.presets button:has(b:text-is("AudioIn"))'); await page.waitForTimeout(500);
await page.click('[data-ain="off"]'); await page.waitForTimeout(400);
const r3 = await level(1200);
check(r3 < 0.005, 'input off: AudioIn is silent (oscillators off) rms ' + r3.toFixed(4));
await page.locator('.side .card').nth(1).screenshot({ path: 'ain_card.png' });
check(errors.length === 0, 'no page errors ' + errors.join(' | '));
console.log(fails ? fails + ' FAILED' : 'all passed');
await browser.close(); server.close();
process.exit(fails ? 1 : 0);
