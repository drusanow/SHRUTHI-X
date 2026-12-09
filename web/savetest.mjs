// Headless check of SHRUTHI X 1.2 on the page: LED layout and states, LOAD
// with categories, saving a user patch (name edit), the user list, and that
// slots and settings survive a reload (EEPROM kept in localStorage).
//   PLAYWRIGHT_MODULE=/path/to/playwright node savetest.mjs
import { createRequire } from 'module';
const { chromium } = createRequire(import.meta.url)(process.env.PLAYWRIGHT_MODULE || 'playwright');
import http from 'http'; import fs from 'fs';
fs.writeFileSync('page.html', '<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + fs.readFileSync('shruthi-bass.html', 'utf8') + '</body></html>');
const server = http.createServer((req, res) => { res.writeHead(200, { 'content-type': 'text/html' }); fs.createReadStream('page.html').pipe(res); }).listen(8768);
const browser = await chromium.launch();
const ctx = await browser.newContext({ viewport: { width: 1280, height: 1400 }, deviceScaleFactor: 2 });
const page = await ctx.newPage();
await page.route('https://fonts.googleapis.com/**', (r) => r.fulfill({ body: '', contentType: 'text/css' }));
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
let fails = 0;
const check = (ok, what) => { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; };
const lcd = () => page.evaluate(() => window.__bassLcd);
const leds = () => page.evaluate(() => window.__bassLeds);
const press = async (id) => { await page.click('#sw-' + id); await page.waitForTimeout(700); };
const pot = async (i, v) => { await page.locator('#pot' + i).fill(String(v)); await page.waitForTimeout(120); };

await page.goto('http://localhost:8768/');
await page.waitForTimeout(2200);
check((await leds()) === 0x01, 'OSC1: LED 1');
await press('osc'); check((await leds()) === 0x02, 'OSC2: LED 2');
await press('osc'); check((await leds()) === 0x03, 'OSC3: LEDs 1+2');
await page.locator('.panel').screenshot({ path: 'save_panel_osc3.png' });
await press('filter'); await press('filter'); check((await leds()) === 0x10, 'PVK: LED 5');
await press('loadsave');
check((await leds()) === 0x80, 'LOAD: write LED');
console.log(JSON.stringify(await lcd()));
check((await lcd()).startsWith('BASS') && (await lcd()).includes('>Sub '), 'LOAD shows BASS / Sub');
await page.locator('.panel').screenshot({ path: 'save_panel_load.png' });
// Load Hoover (preset 18), save it as "Hoover2" in U01.
await page.click('#enc-r'); for (let i = 0; i < 16; i++) await page.click('#enc-r');
await page.waitForTimeout(200);
console.log(JSON.stringify(await lcd()));
check((await lcd()).includes('LEAD') && (await lcd()).includes('>Hoover'), 'LEAD Hoover');
await page.click('#enc-c'); await page.waitForTimeout(200);
check((await lcd()).includes('loaded'), 'loaded');
await press('loadsave');
console.log(JSON.stringify(await lcd()));
check((await lcd()).startsWith('SAVE TO U01  new'), 'SAVE page, U01 new');
await pot(1, 6 * 16 + 4);                          // cursor on character 7
for (let i = 0; i < 55; i++) await page.click('#enc-r');   // blank -> '2'
await page.waitForTimeout(300);
await page.locator('.panel').screenshot({ path: 'save_panel_save.png' });
await page.click('#enc-c'); await page.waitForTimeout(800);
console.log(JSON.stringify(await lcd()));
check((await lcd()).includes('U01/80') && (await lcd()).includes('>Hoover2') && (await lcd()).includes('saved'), 'saved to U01');
check((await page.evaluate(() => window.__bassUserSlots)) === 1, 'user list shows 1 slot');
check(await page.locator('.presets button:has(b:text-is("Hoover2"))').count() === 1, 'Hoover2 button in the user list');
// The same sound to U30 (external EEPROM).
await press('loadsave');
await pot(0, 47); await page.waitForTimeout(200);
console.log(JSON.stringify(await lcd()));
check((await lcd()).startsWith('SAVE TO U30  new'), 'SAVE to U30 (external)');
await page.click('#enc-c'); await page.waitForTimeout(800);
check((await lcd()).includes('U30/80') && (await lcd()).includes('saved'), 'saved to U30');
check((await page.evaluate(() => window.__bassUserSlots)) === 2, 'user list shows 2 slots');
await press('loadsave'); await press('loadsave'); await press('loadsave');  // SAVE MIDI SET
await press('loadsave');  // LOAD
// MIDI page: channel 5, then reload.
await press('loadsave'); await press('loadsave');
await pot(0, 39);
console.log(JSON.stringify(await lcd()));
check((await lcd()).includes('chn') && (await lcd()).includes('  5 '), 'channel 5');
await page.waitForTimeout(600);
await page.reload();
await page.waitForTimeout(2400);
check((await page.evaluate(() => window.__bassUserSlots)) === 2, 'user slots (internal and external) survive a reload');
await press('loadsave'); await press('loadsave'); await press('loadsave');
console.log(JSON.stringify(await lcd()));
check((await lcd()).includes('  5 '), 'channel survives a reload');
await page.click('.presets button:has(b:text-is("Hoover2"))'); await page.waitForTimeout(300);
await press('osc');
check((await lcd()).includes('3saw'), 'program change 44 loads the user Hoover2 (3saw)');
await page.locator('.side .card').first().screenshot({ path: 'save_presets.png' });
check(errors.length === 0, 'no page errors ' + errors.join(' | '));
console.log(fails ? fails + ' FAILED' : 'all passed');
await browser.close(); server.close();
process.exit(fails ? 1 : 0);
