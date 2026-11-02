// Replays a sim/fw_driver trace (B = block, M xx = MIDI byte) through
// web/bass_engine.wasm and writes the 8-bit output, for host/bitexact.sh.
import fs from 'fs';
const [trace, out] = process.argv.slice(2);
const mod = new WebAssembly.Module(fs.readFileSync(new URL('../web/bass_engine.wasm', import.meta.url)));
const e = new WebAssembly.Instance(mod).exports;
e.__wasm_call_ctors(); e.bass_init();
const res = [];
for (const l of fs.readFileSync(trace, 'utf8').split('\n')) {
  if (l[0] === 'B') e.bass_shed(l[1] === 'S' ? 1 : 0);
  if (l[0] === 'B') res.push(...new Uint8Array(e.memory.buffer, e.bass_render(), 40));
  else if (l[0] === 'M') e.bass_midi(parseInt(l.slice(2), 16));
}
fs.writeFileSync(out, Uint8Array.from(res));
