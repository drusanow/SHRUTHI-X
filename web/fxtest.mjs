// Headless check of the effects and Polivoks modes: each new
// preset plays a held note, the filter-mode indicator follows the patch.
import { createRequire } from 'module';
// Prefer a preinstalled Playwright (PLAYWRIGHT_MODULE) over the local one.
const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT_MODULE || 'playwright');
import http from 'http'; import fs from 'fs';
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bass.html', 'utf8') + '</body></html>');
const server = http.createServer((req, res) => { res.writeHead(200, { 'content-type': 'text/html' }); fs.createReadStream('page.html').pipe(res); }).listen(8773);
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
await page.goto('http://localhost:8773/');
await page.waitForTimeout(2400);
await page.click('#btn-sound'); await page.waitForTimeout(700);
const cases = [['Liquid', 'LP'], ['Drive', 'LP · overdrive'], ['Howl', 'BP · FM'], ['Jet', 'LP'],
  ['Dub', 'LP'], ['Siren', 'LP'], ['Ensemble', 'LP'], ['Flange', 'LP'], ['DubStab', 'LP']];
for (const [name, mode] of cases) {
  await page.click(`.presets button:has(b:text-is("${name}"))`); await page.waitForTimeout(500);
  await page.keyboard.down('a');
  const r = await level(1500);
  await page.keyboard.up('a');
  const tail = await level(800);
  const m = await page.textContent('#flt-mode');
  check(r > 0.02 && m === mode, `${name}: rms ${r.toFixed(3)} tail ${tail.toFixed(3)}, filter "${m}"`);
}
// The FX page names the effect and relabels its knobs.
await page.click('.presets button:has(b:text-is("Jet"))'); await page.waitForTimeout(400);
for (let i = 0; i < 3; i++) { await page.click('#sw-mod'); await page.waitForTimeout(700); }
const lcd = await page.evaluate(() => window.__bassLcd);
console.log(JSON.stringify(lcd));
check(lcd.includes('rat') && lcd.includes('fbk') && lcd.includes('flg'), 'FX page shows the flanger');
await page.locator('.panel').screenshot({ path: 'fx_panel.png' });
check(errors.length === 0, 'no page errors ' + errors.join(' | '));
console.log(fails ? fails + ' FAILED' : 'all passed');
await browser.close(); server.close();
