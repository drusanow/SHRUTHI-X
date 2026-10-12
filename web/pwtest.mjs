import { chromium } from 'playwright';
import http from 'http'; import fs from 'fs'; import path from 'path';
const root = process.cwd();
const server = http.createServer((req, res) => {
  let p = decodeURIComponent(req.url.split('?')[0]); if (p === '/') p = '/page.html';
  const f = path.join(root, p);
  if (!fs.existsSync(f)) { res.writeHead(404); return res.end(); }
  const type = f.endsWith('.js') ? 'text/javascript' : f.endsWith('.html') ? 'text/html' : 'text/plain';
  res.writeHead(200, { 'content-type': type }); fs.createReadStream(f).pipe(res);
}).listen(8765);
// Wrap index.html like the artifact skeleton.
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bench.html', 'utf8') + '</body></html>');
const browser = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] });
const ctx = await browser.newContext({ viewport: { width: 1280, height: 1500 }, colorScheme: process.env.SCHEME || 'light' });
await ctx.route('https://cdn.jsdelivr.net/npm/avr8js@0.21.0/+esm', (route) => route.fulfill({ path: path.join(root, 'avr8js.bundle.js'), contentType: 'text/javascript', headers: { 'access-control-allow-origin': '*' } }));
await ctx.route('https://fonts.googleapis.com/**', (r) => r.fulfill({ body: '', contentType: 'text/css' }));
const page = await ctx.newPage();
if (process.env.NOWORKER) await page.addInitScript(() => { window.Worker = function () { throw new Error('blocked'); }; });
page.on('console', (m) => console.log('console:', m.type(), m.text()));
page.on('pageerror', (e) => console.log('pageerror:', e.message));
await page.goto('http://localhost:8765/');
await page.waitForTimeout(4000);
console.log('chips:', await page.textContent('#chip-fw'), '|', await page.textContent('#chip-speed'));
console.log('err hidden:', await page.isHidden('#err'), await page.textContent('#err'));
await page.click('#btn-sound');
await page.click('text=Fold pluck');
await page.waitForTimeout(1500);
// press osc switch
const sw = page.locator('.sw').first(); await sw.dispatchEvent('pointerdown', { pointerId: 1 }); await page.waitForTimeout(120); await sw.dispatchEvent('pointerup', { pointerId: 1 });
await page.waitForTimeout(800);
await page.keyboard.down('h'); await page.waitForTimeout(600); await page.keyboard.up('h');
await page.waitForTimeout(500);
console.log('speed:', await page.textContent('#chip-speed'));
await page.click('#btn-ab');
await page.waitForFunction(() => document.querySelector('#ab-status').textContent.startsWith('Done') || !document.querySelector('#err').hidden, null, { timeout: 120000 });
console.log('ab:', await page.textContent('#ab-status'), '| stock', await page.textContent('#m-stock'), '| fast', await page.textContent('#m-fast'));
await page.screenshot({ path: '../shot_' + (process.env.SCHEME || 'light') + (process.env.NOWORKER ? '_nw' : '') + '.png', fullPage: true });
console.log('lcd drawn?', await page.evaluate(() => { const c = document.getElementById('lcd'); const d = c.getContext('2d').getImageData(0,0,c.width,c.height).data; let dark=0; for (let i=0;i<d.length;i+=4) if (d[i]<80) dark++; return dark; }));
await page.setViewportSize({ width: 400, height: 900 }); await page.waitForTimeout(500);
const sw2 = await page.evaluate(() => [document.documentElement.scrollWidth, document.documentElement.clientWidth]);
console.log('phone scrollWidth/clientWidth', sw2);
await page.screenshot({ path: '../shot_phone.png', fullPage: false });
await browser.close(); server.close();
