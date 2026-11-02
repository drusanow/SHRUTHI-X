// Headless check of shruthi-bass.html: boot, LCD, knob labels, patch load,
// Polivoks mode, audio flowing. NOWORKER=1 forces the page-thread fallback.
import { chromium } from 'playwright';
import http from 'http'; import fs from 'fs'; import path from 'path';
const root = process.cwd();
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bass.html', 'utf8') + '</body></html>');
const server = http.createServer((req, res) => { res.writeHead(200, { 'content-type': 'text/html' }); fs.createReadStream(path.join(root, 'page.html')).pipe(res); }).listen(8766);
const exe = process.env.PW_CHROMIUM;
const browser = await chromium.launch({ ...(exe ? { executablePath: exe } : {}), args: ['--autoplay-policy=no-user-gesture-required'] });
const page = await browser.newPage({ viewport: { width: Number(process.env.W || 1280), height: 1400 }, colorScheme: process.env.SCHEME || 'light' });
await page.route('https://fonts.googleapis.com/**', (r) => r.fulfill({ body: '', contentType: 'text/css' }));
if (process.env.NOWORKER) await page.addInitScript(() => { window.Worker = function () { throw new Error('blocked'); }; });
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
await page.goto('http://localhost:8766/');
const lcdText = () => page.evaluate(() => {
  const labels = [0,1,2,3].map((i) => document.getElementById(`pot${i}-name`).textContent + '=' + document.getElementById(`pot${i}-out`).textContent);
  return labels.join(' ');
});
await page.waitForTimeout(4000);
console.log('speed:', await page.textContent('#chip-speed'));
console.log('knobs after boot:', await lcdText());
await page.click('#btn-sound');
await page.click('text=Acid');
await page.waitForTimeout(2500);
console.log('knobs after Acid:', await lcdText());
await page.click('#sw-filter');
await page.waitForTimeout(1500);
console.log('knobs on filter page:', await lcdText());
await page.click('#sw-filter');
await page.waitForTimeout(1500);
console.log('knobs on filt 2:', await lcdText());
// Turn knob 1 (mode) fully left/right -> BP then LP
await page.fill('#pot0', '0'); await page.dispatchEvent('#pot0', 'input');
await page.waitForTimeout(800);
await page.fill('#pot0', '127'); await page.dispatchEvent('#pot0', 'input');
await page.waitForTimeout(1500);
console.log('mode after knob:', await page.textContent('#flt-mode'), '|', await lcdText());
await page.keyboard.down('a');
const spans = [];
for (let i = 0; i < 10; i++) { await page.waitForTimeout(200); spans.push(await page.evaluate(() => window.__bassStats && [window.__bassStats.span, window.__bassStats.vca])); }
console.log('span/vca while held:', JSON.stringify(spans));
console.log('audio chip while playing:', await page.textContent('#chip-audio'), JSON.stringify(await page.evaluate(() => window.__bassStats)), 'ctx', await page.evaluate(() => document.querySelector('#chip-audio') && (window.AudioContext ? 'ok' : 'none')));
await page.keyboard.up('a');
await page.click('text=Metal pluck');
await page.waitForTimeout(2000);
await page.keyboard.down('k'); await page.waitForTimeout(1500); await page.keyboard.up('k');
console.log('audio chip metal:', await page.textContent('#chip-audio'));
await page.screenshot({ path: process.env.SHOT || 'bass_shot.png', fullPage: true });
console.log('errors:', errors.length ? errors : 'none');
await browser.close(); server.close();
