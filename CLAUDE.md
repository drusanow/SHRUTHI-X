# Shruthi-1 YAM + Braids firmware — project guide for Claude

Custom firmware for a Mutable Instruments **Shruthi-1** with the **Polivoks filter board**, based on bjoeri's
**YAM 0.05**. Goal: less digital, more aggressive / analog / modern VA sound. Owner: David (Mac, Apple silicon).

## Layout

| Path | What |
|---|---|
| `firmware/bass/` | **SHRUTHI X** (v1.3; formerly Shruthi BASS, the directory and make targets keep the old name): 3-oscillator synth firmware (own engine, editor, panel, asm mixer + reverb), reusing YAM's hardware layer and oscillators via `bass/shared.cc` (compiled with `-DBASS_BUILD`). Spec + measured budgets: `docs/bass-synth-spec.md`. Build: `make bass`, CPU table: `make bass-prof`, emulator page: `make web-bass`. |
| `host/` | Host / WebAssembly build of the bass engine (`bass_host.cc` C API, shims for `avr/pgmspace.h`, display, time). `make host` (native test runner), `make wasm` (→ `web/bass_engine.wasm`), `make bass-twins` (asm vs C twins), `make bass-bitexact` (whole firmware vs host build, via `fw_driver` TRACE). |
| `firmware/` | Full YAM source tree (`shruthi/` app, `avrlib/` = vendored pichenettes/avril, `tools/` = avril-firmware_tools). Git history: upstream baseline → gcc-7 build fixes → our changes. `git diff HEAD~1 -- firmware` style diffs show exactly what we changed. |
| `sim/` | simavr harness: `driver.c` (oscillator micro-bench), `fw_driver.c` (whole-firmware run with Timer2/Timer1 interrupt emulation, glitch counter, PC histogram, audio capture, NRPN via MIDI scripts). |
| `sim/scenarios/` | MIDI scripts (`<ms> <hex bytes>` per line). Make new ones with `mkmidi.py`. |
| `web/` | YAM page: browser emulator (avr8js 0.21.0) + analog PWM/filter model, `assemble.py` → `shruthi-bench.html`. Bass page: real-time wasm engine in an AudioWorklet (`bass-voice.js`, `bass.src.html`), `assemble_bass.py` → `shruthi-bass.html`; test `rttest.mjs` (PLAYWRIGHT_MODULE=/path/to/playwright if the local one has no browser). |
| `tools/` | `hex2syx.py` (hex → bootloader SysEx, verified byte-identical against official YAM .syx), `add_strings.py` (insert strings into `resources.cc/.h` with renumbering). |
| `releases/` | Shipped binaries (`.hex`/`.syx`, main + fastpwm), the emulator page, audio preview, upstream YAM zips. |
| `docs/` | User-facing firmware notes, hardware facts, roadmap. |

## Build & verify

Toolchain that all measurements were made with: **avr-gcc 7.3.0 (Atmel 3.7.0), avr-libc 2.0.0, simavr 1.6** = Ubuntu 24.04 packages. Use Docker for byte-identical builds:

```sh
docker build -t shruthi-avr .
docker run --rm -v "$PWD":/work shruthi-avr make check     # builds both firmwares + .syx, compares with releases/
docker run --rm -v "$PWD":/work shruthi-avr make bench     # per-oscillator CPU cost
```

Targets: `make fw` (main), `make fast` (`-DFAST_PWM_CARRIER`, builds in `firmware/build-fast/`), `make syx`, `make size`, `make check`, `make sim`, `make bench`, `make web`.

Homebrew avr-gcc (osx-cross tap) works for experiments but produces different code → **CPU numbers and `make check` won't match**. Re-measure with the sim before trusting anything built with another compiler.

Whole-firmware profiling (from `sim/`, after `make sim`):
```sh
bash prof.sh ../dist/shruthi1_YAM0.05_braids1.elf scenarios/S.txt 1.0   # dsp cycles/block, glitches, min_sp
bash cap.sh  ../dist/shruthi1_YAM0.05_braids1.elf scenarios/S.txt 1.5 out.wav   # 8-bit digital output capture
python3 mkmidi.py scenarios/X.txt "0=45,4=1,8=32" 48                       # NRPN patch offsets=values, then note
```
`cap.sh` starts capturing 100 ms after the last MIDI event, so `<secs>` must exceed that.

Web emulator: `cd web && npm install && python3 assemble.py` → open `shruthi-bench.html`. `npx esbuild avr-entry.js --bundle --format=iife --global-name=avr8js --minify > avr8js.iife.js` regenerates the bundle (reproduces the committed file exactly). Playwright tests: `node pwtest.mjs`, `node audiotest.mjs`.

## Simulator notes

- `fw_driver` raises SPIF 32 cycles after each SPDR write (real fosc/4 timing). Stock simavr 1.6 takes ~2000 cycles per SPI byte, which inflated the LED/switch shift-register cost ~60x in all earlier measurements (YAM's worst block 17.8k -> 13.5k). `SLOWSPI=1` restores the old behaviour.
- `prof.sh` groups `shruthi::` DSP symbols as "dsp"; bass engine symbols land in "other" — read the per-function list, and `pb_max` (worst FillAudioBuffer incl. ISRs, budget 20480) for the verdict.

## Hard rules (things that broke before — do not regress)

1. **`-fno-toplevel-reorder` must stay in `EXTRA_DEFINES`.** `Part::data_access_byte_` indexes `patch_` (100 B), sequencer settings (42 B) and system settings (15 B) as one contiguous array. gcc ≥ 5 reorders statics → every knob edit/NRPN silently writes the wrong byte. After any change touching `part.cc`/statics, verify NRPN edits in the sim.
2. **Flash limit is 64,512 bytes** (bootloader at 0xFC00). Main build: 63,088 used. Fast build: 63,456. Check `make size` every time. Space is found by removing wavetables (`wav_res_waves`, ~129 B/wave) or other tables.
3. **CPU budget:** 20,480 cycles per 40-sample block. Any two oscillators + sub + noise must run with `glitches=0`. New oscillator worst case must be ≤ `hpzpulse` (4968 cyc/block in `make bench`). Drive+fold with two complex oscs + sub + noise is a documented overload.
4. **RAM:** 4 KB, ~270 B free; keep `min_sp` headroom (≥ ~130 B worst case). No delay/reverb buffers — not possible.
5. **Inlining:** gcc 7 won't inline the avrlib math helpers on its own; hot helpers are `always_inline`. Forced inlining exposed broken asm constraints — `S16ClipU8` uses `"=&d"`; several helpers rewritten in C. If you see "register number above 15", it's an `ldi/andi` with an `"=r"` constraint.
6. **Oscillators use `UPDATE_PHASE_MORE_REGISTERS`** (register-local sync pointers). `wav_res_sine` is a raised cosine (0.5−0.5cos), so sine phase offsets are shifted by 0xc000 / inverted — see `RenderSineFold`/`RenderVosim`.
7. **`resources.cc/.h` are edited by hand** (upstream generator is Python 2). Keep `resources/strings.py` in sync; use `tools/add_strings.py`. String IDs are referenced by number in many places.
8. **Waveform enum is persisted in patches.** Only append (after `VOSIM = 50`); never renumber. UI order lives in `oscillator_shape_map` in `editor.cc` (bounded by `sizeof`). Mod destinations likewise: `MOD_DST_DRIVE = 27`, `MOD_DST_FOLD = 28`, append only.
9. **Fast-PWM build:** Timer1 mode 14, `ICR1 = 254`, phase-locked to Timer2 via `TCNT1 = 105 + b + 6`; VCA pin disconnected at 0; output pre-correction `corr = (hb_prev − hb_next)/8`, `hb = (v·(255−v))>>8`. Don't use plain 8-bit fast PWM (256-cycle period drifts against the 510-cycle sample clock).
10. **Bass reverb numerics** (MI-style tank, `bass/reverb.h`): allpass and lowpass products round to nearest; the loop gain `rt` truncates toward zero, and that truncation is what guarantees tails end in exact 0. Dither or error feedback on `rt` leave a permanent ±1 LSB hiss (the rounded allpasses keep it alive); truncating everything kills tails at about -25 dB. Check tails after any reverb change (`scenarios/bass/tail.txt`, high decay).
11. **Bass mixer asm (`MixFour`):** `clr` before `add`, never between `add`/`adc` (clears carry); r1 holds the product after `mulsu`, so it is not a zero register there. `mulsu` operands must be r16–r23 (constraint "a").
12. **Bass shared-code guards:** YAM files compiled into the bass build change only under `#ifdef BASS_BUILD` (user wavetable size, naive low-note saw/PWM, sync threshold, `BASS_UNUSED` fn_table stubs, `wav_res_waves` dropped from `waveform_table`, wavequence dispatch). `make check` must keep passing.
13. **Bass RAM map is fixed** (`bass/makefile` `EXTRA_LD_FLAGS`): reverb 8 pages at 0x100, shaper 2 pages at 0x900, audio ring at 0xB00, MIDI ring at 0xB80, `.data`/`.bss` from 0xBA0 (no alignment gaps). The asm relies on that alignment for carry-free addressing. Stack headroom after this: ~258 B at the deepest point measured (rule 4 still applies: check `min_sp`). The audio ring is 120 bytes (3 blocks) so blocks never wrap. The ISR is naked: it may only touch r24, r25, r30, r31 and SREG.
14. **Bass wavetables** are generated: edit `tools/bass_wavetables.py`, never `bass/wavetables.cc`. One array per table (AVR objects are limited to 32 KB). Mip m stores (128 >> m) + 1 bytes per frame; `RenderWavetable` has one asm loop per mip size. Append new tables at the end (shape numbers are stored in patches). 1.6 removed `wdig` and `wgls` at David's request, which renumbered the later tables: only do that with his agreement and say so in the release notes.
15. **Patch v3** (82 bytes): matrix at offset 44 (`kModMatrixOffset`), 3 bytes per slot, name 68-75, then 76 osc operator, 77 osc 3 sync, 78 dirt shape, 79 filter gain (64 = unity), 80 decimate, 81 bits (low nibble) + FX type (high nibble, v1.6; editor virtual offsets `kOfsBits`/`kOfsFxType`). Append only. Sim scenarios use these offsets (reverb mix is 41).
16a. **Factory presets are generated**: edit `tools/bass_presets.py` (writes `bass/presets.{h,cc}` and `web/presets.json`), never the outputs. Stored packed (differences from Init, unpacked by `ReadPreset`). The B-/L-/P-/D- prefix in the script sets the category (`preset_category`) and is stripped from the stored name (8 characters, unique). After changing presets, run `web/presettest.mjs` (levels) and the per-preset sim profile (`sim/scenarios/x/`).
16b. **EEPROM** (`bass/storage.cc`): magic + layout version at 0-1, settings at 2, user slots U01-U24 from 16 (24 × 82 B); U25-U80 in the external 24LC64 (I2C, slot i at 82·(i-24), empty = 0xff name byte, magic at 0x1ff0). Writes and external reads only through `Storage::Poll` (internal: one byte per main-loop pass; external: TWI interrupt, ≤16-byte chunks), never blocking once audio runs. Sim test of the I2C path: `sim/ext_test.sh`. Changing `Settings` or the layout: bump `kLayoutVersion` (the chip reformats). Program numbers: presets 0..kNumPresets-1, then user slots. Host UI test: `make -C host ui_test && host/ui_test`; page test: `web/savetest.mjs`.
16. **Bass MIDI** arrives through `USART0_RX_vect` (RXCIE0 set in Init), not the sample ISR.
17. **Emulator `fastTimers`** (avr8js tests of the bass hex: `speedtest.mjs` etc.; the bass page itself runs the wasm build): valid only while the firmware uses timers 1/2 solely for the 510-cycle overflow interrupts and PWM. If firmware starts reading TCNTx or using compare interrupts, use the exact avr8js timers.
18. **Bass C twins:** every AVR asm routine in `firmware/bass` has a C twin in the `#else` branch, and the host/wasm build must stay bit-exact with the AVR build. After any asm or engine change: `make bass-twins` and `make bass-bitexact`, then `make web-bass`. The host build has 32-bit `int` (AVR: 16-bit) and no `-fshort-enums`: keep arithmetic in explicit `int8/16_t` casts.
18a. **LCD custom characters** (v1.4): page names use a tall solid 5x7 pixel font (rows doubled, 1 cell wide, both rows), stored in `tall_font` in `bass/editor.cc`. The 8 CGRAM slots are 4 pairs (top/bottom of one letter), printed as codes 8-15 (code 0 would end the string). `LoadPage` assigns pairs (letters already loaded stay), `Editor::Tick` queues one pair per pass through the LCD output queue (`UploadPair`, ~35 ms each, needs `writable() >= 40`) and then calls `display.ForceMoveCursor()` (avrlib/devices/buffered_display.h) so the next text write re-sends its address; letters still loading draw blank. Only the splash X (pair 0) is written with the blocking `SetCustomCharMap` in `Editor::Init`, before audio starts. A page name has at most 4 letters, from `tall_chars`. The host shim models CGRAM and the queued writes (`bass_cgram()`); `sim/fw_driver` `LCDSIM=1` decodes the real LCD pins (DDRAM + CGRAM).
18b. **Sync buffers borrow `dry` and the sub's half of `mix_b`** while the oscillators render (both are only written later in `Mix`). Keep that order if you move code. Soft sync = sync byte 2 in YAM's `UPDATE_PHASE` macros (`BASS_BUILD` only).
19. **Inline asm inputs with equal constant values can share a register** (gcc merged a `zero` input with an accumulator that also started at 0 in `VcaGroup`). Clear scratch/zero registers inside the asm and declare them as early-clobber outputs.
20. Nothing has been tested on real hardware yet. Be explicit about "sim-verified" vs "hardware-verified".

## Hardware facts (ATmega644p @ 20 MHz)

- Audio: 8-bit phase-correct PWM on OC1B (`OCR1B` = data 0x8A). Sample clock = Timer2 overflow, 20 MHz/510 = 39,215 Hz. 40-sample blocks, 128-sample ring buffer.
- VCA CV on OC1A (0x88). Cutoff OC2B (0xB4), resonance OC2A (0xB3).
- Switches via SPI shift register, active-low: 0x20 SW1, 0x10 SW2, 0x08 SW3, 0x04 SW4, 0x02 MODE, 0x01 LOAD/SAVE. LEDs latch on PD2 rising edge.
- LCD HD44780 16×2, 4-bit on PORTC (RS PC2, E PC3, D4–7 PC4–7). Encoder PB1/PB0, click PB2 (1 detent = 4 quadrature steps). Pots ADC0–3. MIDI UART0 31,250 baud.
- NRPN: CC99=0, CC98=offset, CC38=value (CC6=1 first for values >127). Patch offsets: 0/4 osc shapes, 1/5 params, 8 mix, 9 sub, 10 noise, 12 cutoff, 13 resonance, 14 env1→vcf, 16–23 envelopes, 32+3·row mod matrix (src, dst, amount). Mod sources: LFO1=0, OFS=9, ENV1=19.
- Bootloader SysEx: `F0 00 20 77 00 02 7E 00` + nibblized 256-byte page + checksum + `F7`; end with `F0 00 20 77 00 02 7F 00 F7`. Bootloader checks bit 0 of an LSB_FIRST switch read at power-on (`bootloader.cc:205`) — documented as holding the leftmost switch (S1); if that fails on hardware, try LOAD/SAVE. In bootloader mode LEDs show 0x55.
- Patches live in EEPROM (internal + external I2C), not flash — reflashing keeps them. Factory bank: `firmware/shruthi/data/factory_data/`.

## Working style for this project

- Diagnose before fixing; measure in the sim before claiming performance.
- After any firmware change: `make size`, `make bench` (if oscillators touched), `prof.sh` on the heavy scenarios (two complex oscs + sub + noise), and an NRPN edit check.
- Ship both `.syx` variants in `dist/`, update `docs/firmware-notes.md`, and only then copy into `releases/` (`make check` will then need the new releases).

## Current status / next up

See `docs/roadmap.md`.

18b. **Audio input and MIDI CC** (v1.5): the Shruthi's audio input is analog (filter board), so firmware only gates it (VCA) and filters it; never claim it reaches the digital FX. `DST_AUDIO` ("aud") sets the analog VCA opening for it; with an aud slot the amp envelope is applied digitally (`Mix`, or the reverb path). MIDI CC map: `cc_map` / `cc_alias` in `bass/editor.cc` (one CC per page parameter, OSC1..FX). Adding or reordering page parameters changes the CC map: update the table, README and the page's MIDI CC card. Presets: AudioIn is 42 (v1.6), Init must stay last (preset_base / Engine::Init).
18c. **Effects and Polivoks modes** (v1.6): reverb, chorus, flanger and echo share `bass_reverb_mem` (one per patch; type change clears it page by page). Chorus/flanger loop = `bass_fx_mod` asm in `bass/fx.cc` (AVR ABI: args from r25 down, every argument rounded to an even register pair; uint8 `h` arrives in r18) with C twin `DelayFx::Mod` in `bass/fx.h`; twin test `host/test/twin_fx.cc`; effect scenarios `sim/scenarios/bass/t_wt3x_{cho,flg,ech}_*`. `filter_mode` bits: 0 BP, 1 overdrive, 2 FM; routing-byte bits 1/0 are active-low. Page tests: `web/fxtest.mjs`.
