# SHRUTHI X — firmware spec

(Formerly Shruthi BASS. The source stays in `firmware/bass/` and the make targets keep the `bass` name.)

A from-scratch mono synth firmware for the Shruthi-1 with the Polivoks board. It has:

- three full oscillators
- detailed wavetables for non-bass sounds
- drive and fold
- a dense reverb

It has no sequencer, no arpeggiator and no other engines.

It reuses YAM's proven hardware layer and the oscillator code. Everything else is new and lives in `firmware/bass/`. It is flashed the same way as YAM, through the same bootloader, and you can always go back to YAM.

**Status:**
- **Stages 1–3 are done** (simulator-verified). Stage 3 added the Shruthi-style modulation matrix, two LFOs and the bigger, darker reverb (see "Stage 3"). Patch format is now v2 (76 bytes).
- **It has not been tested on hardware.**
- **Browser emulator:** `web/bass.src.html` → `make web-bass` → `web/shruthi-bass.html`.
- **Next:** stage 4 (patch storage and browser, names, soft-takeover, CC map).

## Signal flow

```
osc1 ─┐
osc2 ─┤                                   ┌─ reverb off: ──────────────────────────► PWM ─► Polivoks ─► analog VCA (env)
osc3 ─┼─► mixer ─► noise ─► fold ─► drive ─► soft clip ─┤
sub  ─┘   (16-bit,                         └─ reverb on: digital VCA (env) ─► + reverb ─► PWM ─► Polivoks ─► VCA held open
           saturating)
```

- **Mixer:** each source contributes up to half scale. Two sources at full level reach full scale, and anything beyond that saturates softly through the cubic soft clipper. Stacking all three oscillators therefore overdrives the mixer, much like an analog mixer.
- **Reverb mode:**
  - The reverb sits before the analog filter. That's the only place it can go: the PWM output is the only audio path.
  - For tails to ring after note-off, the amplitude envelope is applied digitally before the reverb, and the analog VCA is held open.
  - The Polivoks filter therefore also shapes the tail. With a static cutoff that's "reverb into filter". With a filter envelope, the tail follows the filter.

## Stage 2 results

Worst 40-sample block in the simulator (ISR included, budget 20,480), `make bass-prof`:

| Patch (all + sub) | C2 | C4 | C6 |
|---|---|---|---|
| 3 saws | 11.6k | | |
| 3 saws + reverb | 15.7k | 18.1k | 18.4k |
| 3 saws + noise/fold/drive + reverb | 16.2k | 18.6k | 18.9k |
| 3 squares + reverb | 17.5k | 20.1k | 19.9k |
| sync + 2 saws + reverb | 18.5k | 20.2k | 20.3k |
| 3 crossfading wavetables + reverb | 18.0k | 17.9k | 17.8k |
| 3 crossfading wavetables + noise/fold/drive + reverb | | | 18.3k |

Lowest stack point leaves 858 bytes. Flash 55.2 KB of 64.5 KB (about 9 KB free for stages 3–4). RAM 3.3 KB static.

What changed:
- **Audio ISR** in hand-written asm with its own buffers (`bass/audio_io.h`): 120-byte ring = 3 blocks, so a block never wraps and the mixer stores with `st X+`. 77 → 62 cycles/sample.
- **Mixer** (`MixFour`, asm): 4 sources + noise, s8 saturation, then one lookup in a RAM **shaper table** that bakes fold → drive → soft clip. Fold and drive cost nothing per sample; the spare table is rebuilt 32 entries per block (8 blocks) when their settings change, then swapped.
- **Sub oscillator**: 3-register phase loop in asm, ~10 cycles/sample.
- **Reverb output path**: per group of 4 samples, VCA gain stepped at 9.8 kHz, wet scaled once per tick, saturating 8-bit adds.
- **Naive saw/square below C3** (`kNaiveBelowNote`, BASS_BUILD only): on an 8-bit output the first folded harmonic is ~ -43 dB, under the quantization floor. Same phase and one-sample delay as the BLEP path, so glides across the threshold are seamless. Sync goes naive from C6 up.
- **Flash**: unused YAM renderers stubbed (`BASS_UNUSED`), old wave data dropped: 37 KB → 17.5 KB before the new tables.
- **Wavetables**: `tools/bass_wavetables.py` → `bass/wavetables.{h,cc}`: 6 tables (analog, harmonic, vocal, metal, fold, digital) × 16 frames × 128 samples (+1 guard) × 3 mips (64/21/7 harmonics, switched at notes 64 and 80) = 37 KB. Oscillator `bass/wavetable_osc.h` (asm): ~54 cycles/sample crossfading, ~32 on a frame; output verified against the generator within ~1 LSB.

## Stage 3

**Modulation matrix** (`patch.h` v2, `engine.cc` UpdateControl), modelled on the original Shruthi:
- 8 slots of source → destination → amount (−63..63), edited on the **mod → matrix** page (knob 4 picks the slot).
- Sources: LFO 1, LFO 2 (bipolar), filter env, amp env, velocity, note (bipolar, around C4), mod wheel (CC1), aftertouch, pitch bend (bipolar), random (per note), noise (bipolar, per block), constant.
- Destinations: pitch (all / osc 1–3, full scale ±16 semitones), oscillator parameter (all / osc 1–3: wavetable scan, PWM, sync ratio…), levels (osc 1–3, sub, noise), cutoff (±full range), resonance, drive, fold, VCA, LFO 1/2 rate, reverb send.
- VCA slots multiply, Shruthi style: the amount is a depth (velocity → VCA = velocity sensitivity, LFO → VCA = tremolo).
- Fixed routes kept: filter env → cutoff (`env`), keytracking, pitch envelope.
- Two LFOs: triangle, sine, square, saw down, saw up, S&H; rates modulatable.
- Verified on the firmware: square LFO → cutoff swings the CV 0–255; velocity → VCA (depth 63) gives 252 at velocity 127, 59 at 30; wheel → pitch 1 (+63) moves 65.4 → 162 Hz (15.7 semitones); LFO 2 → wavetable scan moves the timbre.

**Reverb**: tank at 1/8 rate (4.9 kHz, ~2.4 kHz band), 6 pages (1.5 kB, ~310 ms of delay memory), two delays per side with damping between them, input at full level. Tail on the test pluck: ~2.2 s to silence (was ~0.5 s), spectral centroid ~1.8 kHz (was ~4 kHz). Tails still decay to exact zero.

**CPU work**: MIDI moved to the UART receive interrupt (out of the sample ISR); reverb-mode output (digital VCA + wet interpolation) in asm, ~23 cycles/sample; shaper rebuild 16 entries/block; sync goes naive above G5.

**CPU (worst block / glitches, v2 scenarios, `make bass-prof`)**: 3 saws + sub 12.4k; + reverb 18.1k (C6); + noise/fold/drive 18.6k; 3 squares + reverb 20.1k; sync + 2 saws + reverb 20.3k; 3 crossfading wavetables + fx + reverb 18.1k; the same + 8 busy matrix slots (LFOs on drive, fold, scan, pitch) 21.2k peak but no glitches (the 3-block ring absorbs it). **Known overload**: hard sync above C4 + noise/fold/drive with LFOs on drive and fold + reverb + 8 busy slots averages 5–10% over; the LCD shows `!`.

**Memory**: flash 56.3 KB of 64.5 KB; RAM 3.6 KB static, ≥ 337 bytes of stack headroom at the deepest point measured.

**Emulator** (`web/shruthi-core.js` `fastTimers`): avr8js spent half its time scheduling a clock event per CPU cycle per timer (prescaler 1). The bass page raises the two interrupts the firmware uses itself: ~2× faster (54% → 109% of real time on a 2.1 GHz Xeon; identical LCD, CVs and audio level). Audio now streams through one ring buffer and a ScriptProcessor that resamples and filters per sample (TPT state-variable filter for the Polivoks), instead of one scheduled buffer per 10 ms chunk, which caused the stutter. "Render a riff" renders 6 s offline for slow browsers.

## Stage 3.1: real-time browser build, reverb input fix

**Real-time page.** The avr8js emulator could not run the chip reliably in real time, so the page now runs the firmware's own C++ instead of emulating the CPU:
- `host/` builds `firmware/bass` (engine, editor, wavetables, MIDI handler) plus the reused YAM oscillators/envelopes for the host (`make host`, g++) and for WebAssembly (`make wasm`, clang + wasm-ld, freestanding, 69 KB, no imports). `bass_host.cc` replaces `main.cc`/`panel.cc` with a small C API (render block, CVs, MIDI byte, switch, pot, encoder, click, LCD text, LEDs).
- Every hand-written AVR asm routine has a C twin under `#ifdef __AVR__ … #else` (MixFour, RenderSub, SatAddOut, VcaGroup, WetGroup, Reverb::Tick, RenderWavetable); `avrlib/op.h` uses its C helpers off-AVR. The AVR build's audio is unchanged.
- The page (`web/bass.src.html` + `web/bass-voice.js`) runs the wasm in an AudioWorklet on the audio thread, with resampling and the Polivoks/VCA stand-in; ScriptProcessor fallback on the page thread. About 700× faster than real time in Node, so there is no buffering and nothing to stutter.

**Verification.**
- `make bass-twins` (`host/test/twins.sh`): each asm routine and its C twin, built from the same test source for the AVR (run in simavr) and the host, must give identical bytes.
- `make bass-bitexact` (`host/bitexact.sh`): `fw_driver` traces every `Engine::ProcessBlock` and every MIDI byte the firmware consumed; the host build replays that schedule; the 8-bit output must match the AVR's sample for sample, and the wasm build must match the native one. All scenarios match block for block (scenarios that fire NRPN bursts underrun briefly in the sim during the burst; the blocks are identical, only played later).

**Bug found by the twin test (fixed).** In `VcaGroup` (reverb input: digital VCA + group average), gcc put the asm's `zero` input and the running sum `sl` in the same register (both started at 0), so `adc sh, zero` added the running sum. The reverb has been fed a distorted average since stage 2. Fix: zero/sl/sh are outputs cleared inside the asm (+3 cycles per group). Tails still decay to exact zero (~2.2 s on `tail.txt`).

## Stage 3.2: Mutable Instruments-style reverb

David: the reverb "still doesn't sound very big or dense"; asked for something like the Mutable Instruments reverb.

**Diagnosis (Python models, `scratchpad` only):** the MI reverb (`clouds|rings|elements/dsp/fx/reverb.h`, Griesinger topology) rings for 4+ s in float. The same design with the stage-3 numerics (every product truncated toward zero) died within ~0.5 s: truncation removes up to half of a small signal per multiply, so the tail collapsed below ~-25 dB. Our old impulse response was gone after 0.44 s. Storage format test: 8-bit truncated linear 0.35 s audible, 8-bit µ-law 1.9 s (= float), 8-bit rounded linear sustains a limit cycle. µ-law with 16-bit loop math costs ~700 cycles/tick: too much (sync above C4 + reverb averaged 19.8k of 20.48k).

**Design (`bass/reverb.h`):**
- MI topology and proportions: 4 input allpass diffusers (g = 0.625), one figure-of-eight loop of 2 × (LP → 2 allpasses → long delay), AP1 smeared by a 0.5 Hz LFO, the loop-closing delay read through a 0.3 Hz LFO (interpolated). Loop 470 ms (MI 483 ms).
- Tank at 1/10 of the sample rate (3.92 kHz, 4 ticks per block, groups of 10 samples for the VCA/average and wet interpolation), 8 pages (2 kB) of 8-bit memory; DEL1 and DEL2 are cascades of page segments.
- Numerics: allpass/lowpass products rounded to nearest, loop gain truncated toward zero (exact silence at the end), input at full level, output (L + R) / 2. Stochastic rounding and error feedback on the loop gain were tried and rejected (persistent ±1 LSB hiss).
- Parameters: decay 0..127 → loop gain 160..244; damping → loop lowpass 255..17 (as before); mix → wet gain.

**Results (firmware, host build, bit-exact with AVR):** pluck at decay 115: -30 dB after 3.2 s (stage 3: 2.0 s), silent after 3.9 s (2.2 s). Held note at decay 127: -30 dB after 8.5 s (4.4 s), silent after 10.9 s (5.7 s). Loud sustained full-scale input saturates the loop lightly.

**Cost and memory:** `Reverb::Tick` 377 cycles/tick (1,510/block; stage 3 ~1,100). LFOs updated once per block. RAM: page buffers moved to a fixed map at the bottom of SRAM (reverb 0x100, shaper 0x900, audio 0xB00, MIDI 0xB80, `.data` from 0xBA0), which removed ~560 B of alignment gaps; stack headroom ~258 B. Flash 56.7 KB.

**Overload guard:** if playback is less than one block ahead when a block starts, that block skips the tank (wet holds 1 ms) instead of dropping samples. All normal scenarios: 0 glitches (sync above C4 + reverb now averages 20.1k). The documented overload (`t_mod_sync_hi/top`) glitches about half as often as before (157/229 vs 287/498 per 1.3 s). `fw_driver` traces skipped blocks (`BS`), so `make bass-bitexact` still compares sample for sample.

## SHRUTHI X 1.0

David asked for: rename to SHRUTHI X; more oscillator mix options (ring, sum, hard and soft sync); 20 more presets covering bass, pads, leads and percussion, with category prefixes; full-screen page names; a load screen with an animation; more control over the Polivoks.

**Oscillator operators** (patch byte 76, page mix → OPS `op2`): `sum`, `rng` ring (osc 2's slot plays osc 1 × osc 2, asm `RingMod`, ~18 cycles/sample), `xor`, `hsy` hard sync, `ssy` soft sync (restart only when the slave is in the second half of its cycle), `r+s` hard sync then ring. Byte 77 `sy3`: osc 3 sync to osc 1 (off/hard/soft). Osc 1 renders as master even at level 0. Sync uses YAM's existing per-sample sync buffers (they were wired to an all-zero buffer before), so it works on every shape except the wavetables. Verified: sync locks osc 2 to osc 1's period (356 vs 357 samples).

**Polivoks drive section.** The board only takes cutoff, resonance and LP/BP from the firmware, so the new control is all pre-filter: byte 78 dirt shape (cubic, hard, tube, rectify, sine, fuzz), 79 level into the filter (64 = unity, up to 2x with clipping), 81 bit reduction (8 to 1 bits): all baked into the existing 256-entry shaper table, so they cost nothing per sample. Byte 80 decimate (sample-and-hold, 1-16x) ~8 cycles/sample when on. Pages: mix → DIRT (`drv fld shp bit`), filter → PVK (`mod gai drv dec`).

**Presets:** 34 in flash (`tools/bass_presets.py`): 10 bass, 9 lead, 9 pad, 5 drums/percussion, init. (v1.2: the B-/L-/P-/D- prefixes are gone from the names; a category table drives the LOAD page's BASS/LEAD/PAD/PERC line.) Loaded from LOAD (knob or encoder chooses, push loads) or by MIDI Program Change 0-33. All 30 profiled in the simulator at a low and a high note: 0 glitches, heaviest P-Sweep 18.1k of 20.48k cycles.

**UI:** page names drawn full screen for 0.5 s in a 2-row big font in the style of the classic HD44780 big fonts (8 custom segments: rounded top corners, top/bottom bars, two middle-bar halves and two diagonals, plus the ROM full block; letters 3 cells wide, M and V 4, X 2). It replaced a first, chunkier half-block font that David found hard to read; the diagonals make M, N, V, K and X legible (names: OSC1-3, MIX, OPS, DIRT, FILT, PVK, AMP, FENV, PTCH, LFO, MOD, VERB, LOAD). Power-on splash (1.6 s): a block wipe crosses both rows and returns, revealing "SHRUTHI" / "v1.0", and the big X flashes. Any panel input skips it.

**Wavetables:** 10 tables (shapes 13-22): the six originals plus `wsyn` (hard-sync sweep, ratio 1 → 6.5), `wres` (saw through a resonant 2-pole LP sweeping harmonic 2 → 40), `wstr` (string ensemble: soft → bright with two body formants), `wgls` (glass: sparse struck-bar partials climbing across the scan). To make room, mips 1 and 2 store 64 and 32 samples per frame instead of 128 (they hold 21 and 7 harmonics, so band-limiting stays exact); mip 0 of the original tables is byte-identical, so notes below E4 sound exactly as before. One asm loop per mip size (twin-tested). Each table: 3,632 B (was 6,192).

**Also:** switching the reverb on (e.g. a preset change) now clears its 2 kB one page per block with the tank muted, instead of all at once (that overran a block: a click on preset change). RAM: the two new sync buffers reuse `dry` and the sub buffer; stack headroom ≥ 240 B. Flash 61.9 of 64.5 KB.

## Patch (82 bytes, v3, NRPN number = byte offset)

| Offsets | Fields |
|---|---|
| 0–14 | 3 × osc: shape, param, range (±24 semitones), detune (±64 ≈ ±50 cents), level |
| 15–17 | sub level, sub shape (square, triangle or pulse, at −1 or −2 octaves), noise |
| 18–19 | drive (1–16×), fold (1–9×) |
| 20–24 | cutoff, resonance, filter env amount (±63), keytrack, Polivoks mode (0–7: bit 0 BP, bit 1 overdrive, bit 2 FM feedback; v1.6) |
| 25–32 | amp ADSR, filter ADSR |
| 33–36 | pitch env (±63 → ±31 semitones, for punch), pitch decay, glide, legato |
| 37–40 | LFO 1 rate, shape; LFO 2 rate, shape |
| 41–43 | effect mix (0 = off, analog VCA), effect p1, p2 (reverb: decay, damping; chorus: rate, depth; flanger: rate, feedback; echo: time, feedback) |
| 44–67 | modulation matrix: 8 × (source, destination, amount) |
| 68–75 | name |
| 76–77 | osc 2 operator (sum, ring, xor, hard sync, soft sync, ring + sync), osc 3 sync (off, hard, soft) |
| 78–81 | dirt shape, level into the filter (64 = unity), decimate (0–15), byte 81: bits removed (low nibble, 0–7) and effect type (high nibble, 0 reverb, 1 chorus, 2 flanger, 3 echo; v1.6) |

## UI (v1.2)

Each of the six buttons is a page group. Pressing a button again steps through that group's pages; each page announces its name full screen for 0.5 s. The pots edit the four parameters shown on screen. The encoder nudges the focused parameter, which is the last pot moved. Click moves the focus; a long press loads the init patch.

LEDs follow YAM's layout (one row of 8 over the 6 buttons: two over button 1, one over 2, two over 3, one over 4, then the green mode and write LEDs over 5 and 6). The LED(s) above a button light for its pages; where a button has two, they tell the pages apart. During the splash a light runs across all 8.

| Button | LEDs | Pages |
|---|---|---|
| 1 | 1 / 2 / both | OSC1 · OSC2 · OSC3 (shp prm rng det) |
| 2 | 3 | MIX (os1 os2 os3 sub) · OPS (op2 sy3 noi sbw) · DIRT (drv fld shp bit) |
| 3 | 4 / 5 | FILT (cut res env trk) · PVK (mod gai drv dec) |
| 4 | 6 | AMP · FENV (ADSR) · PTCH (pen pdc gld lgt) |
| 5 | mode | LFO (rt1 sh1 rt2 sh2) · MOD (src dst amt slt) · FX (mix p1 p2 typ; p1/p2 labels follow the type; was VERB before 1.6) |
| 6 | write | LOAD · SAVE (write LED blinks) · MIDI (chn out prg bnd) · SET (tun oct pot) |

**LOAD:** any knob or the encoder picks a program: the 34 factory presets (category in capitals on the top line: BASS, LEAD, PAD, PERC, INIT; no prefix in the name), then the 80 user slots (USER, U01-U80; "(empty)" if unused, "(n/a)" for U25-U80 without the external EEPROM). Push loads. MIDI Program Change 0-33 = presets, 34-113 = user slots (empty slots are ignored).

**SAVE** (press load/save on LOAD): knob 1 picks the user slot (top line says `new` or `used`), knob 2 moves the cursor in the 8-character name, knob 3 or the encoder changes the character (space, A-Z, a-z, 0-9, `-+#&!.`); push saves, then shows the slot on LOAD as "saved". Pressing load/save again leaves without saving.

**MIDI:** `chn` receive channel (omn, 1-16), `out` MIDI out (off, thr: soft thru, each received byte is copied to the UART in the receive interrupt), `prg` program change receive, `bnd` pitch-bend range (1-12 semitones, default 2). **SET:** `tun` fine tune (±64 = ±half a semitone), `oct` transpose ±2 octaves, `pot` knob mode (jmp, or snp: a sound parameter follows the knob only after the knob reaches or crosses its value, reset on page change and patch load). Settings are saved automatically.

**Storage** (`bass/storage.{h,cc}`), v1.3: U01-U24 in the internal EEPROM, U25-U80 in the Shruthi-1's external I2C EEPROM (24LC64, 8 KB, the chip YAM keeps its 64 external patches in), as below. Internal EEPROM, 2 KB. Byte 0 magic 'X', 1 layout version, 2-8 settings, user slots from 16 (24 × 82 B = 1,968 B). Empty slot = 0xff in its first byte. A chip without the magic (new, or used by YAM) is formatted at power-on (blocking, before audio starts; ~0.1 s). Writes run in the background: one byte per main-loop pass when the EEPROM is ready (3.4 ms per byte, unchanged bytes skipped), so a save (~0.3 s) does not interrupt the audio. Loading a program while a save is still writing finishes the save first. The host/wasm build keeps both EEPROMs in arrays the page stores in localStorage.

**External EEPROM** (v1.3): slot U25+i at address 82·i (56 slots, 4,592 B); empty = 0xff in the slot's first name byte; magic 'X' + version at 0x1ff0. At power-on the firmware reads the magic (no chip: U25-U80 show "(n/a)", ~16 ms lost once); without it, it writes 0xff to the 56 name markers and the magic (~0.3 s, once; this erases what YAM kept there). TWI at 100 kHz like YAM, interrupt-driven, one transaction at a time (`TwiStart`, ISR walks address + data). Saves: chunks of up to 16 bytes within a 32-byte page, the chip's 5 ms write cycle handled by retrying when it does not acknowledge (~80 ms per patch). Loads: the patch is read into an 82-byte buffer (~8 ms) and copied in one go, after any save in progress. LOAD/SAVE pages read a slot's 8-byte name in the background and redraw when it arrives. Cost: TWI interrupt ~0.8k cycles per block while a transfer runs (heaviest preset 18.9k + 0.8k < 20.48k). Simulator test `sim/ext_test.sh` (fw_driver `EXT=` attaches a 24LC64 model with page writes and busy NACKs): formatting foreign data, program change to U25, background save to U28, 0 glitches.

**Flash for 1.3:** factory presets are stored as differences from Init (10-byte mask + changed bytes, names in their own table; 2,788 → 1,855 B), the separate init patch is gone (Init = last preset), and the build links with `-mrelax` (−300 B, checked bit-exact). Flash 64.1 of 64.5 KB. RAM: +100 B for the load buffer, name cache and TWI state; the panel event queue went from 32 to 16 entries; stack headroom ~147 B.

## Measured budgets (simavr, avr-gcc 7.3)

**CPU:**
- 20,480 cycles per 40-sample block (39.2 kHz). The figures below are worst-case blocks with the ISR included.
- Rule of thumb from the profile:
  - audio interrupt: about 3.1k
  - UI and control: about 1.5k
  - mixer: about 2.5k (clean) or about 4.9k (reverb path)
  - reverb tick: about 1.8k per block (177 cycles per tick, ×10)

| Patch | Worst block | Result |
|---|---|---|
| 3 saws + sub | 16.2k | ✓ |
| 3 morph + sub | 18.6k | ✓ |
| 3 saws + sub + reverb | 21.5k | ✗ slightly over |
| 3 squares + sub + reverb | 24.8k | ✗ |
| sync + 2 saws + sub + reverb | 23.7k | ✗ |
| 3 wavetables + sub + reverb | 30.4k | ✗ |

**Stage 2 savings (estimates; each will be measured):**

| Item | Now | Target | Saving |
|---|---|---|---|
| Audio ISR as hand-written asm | 3.1k | ~1.2k | ~1.9k |
| Reverb-mode output path (fused asm loop) | 4.9k | ~2.5k | ~2.4k |
| Sub oscillator folded into the mixer loop | ~1.2k | ~0.5k | ~0.7k |
| Wavetable oscillator (see below) | 4.6k each | ~2.5k each | ~6k for three |
| Square/PWM oscillator (shared BLEP path) | 3.3k | ~2.6k | ~2k for three |

These bring three saws plus reverb to about 16.5k and three wavetables plus reverb to about 19.5k. Rule for the engine: every oscillator must cost **≤ 2.8k worst case**. Shapes above that (sync, morph, FM) stay available, but the UI shows `!` if a patch overloads.

**Flash:** 37 KB used of 63 KB (it still carries YAM's whole resource table, roughly 14 KB of which is wavetables). About 26 KB is free now. With the YAM tables trimmed, there's roughly 30–35 KB for new wavetables.

**RAM:**
- 2.17 KB used, including a 1 KB reverb, with about 1.9 KB free. The deepest stack seen is under 100 bytes.
- A **2 KB reverb fits on the stock ATmega644P** (`REVERB_SIZE` 2048: 8 pages, about 210 ms of delay memory).

## Oscillators (stage 2)

- **VA (from the YAM/Braids work):** saw, square/PWM, triangle, CS-80 saw, morph, sync saw/square, sine fold, 3saw, FM, CZ reso and VOSIM. Above note ~90 they fall back to cheap naive versions, as now.
- **New band-limited wavetable oscillator:**
  - Each table holds up to 16 single-cycle frames of 128 samples.
  - Each frame is stored as 3 pre-filtered versions (mip levels at 3 octave zones), so there's no aliasing at any pitch.
  - Scanning (param + LFO) crossfades between neighbouring frames.
  - Target: ~60 cycles per sample (2.4k per block). It reads 2 frames × 1 interpolated lookup, inlined, with the phase in registers.
  - About 6 KB per table (16 × 128 × 3). With roughly 30 KB of budget that's about 5 large tables, or more with fewer frames or two mip levels.
- **Candidate tables:**
  - "Analog" (saw → square with formants)
  - "Metal" (FM/ring spectra)
  - "Vocal" (formant sweep)
  - "PPG"-style digital
  - "Harmonic" (additive, 1 → 16 partials)
  - "Grit" (bit-reduced, folded)
  - The tables are generated by a Python tool in `tools/`, so they're reproducible and editable.

## Reverb (stages 1–3; replaced in stage 3.2, see above)

The design is a Dattorro-style figure-of-eight tank:

- two input allpasses
- left branch: one allpass and a delay
- right branch: two allpasses and a delay
- damping in both branches

It runs at 9.8 kHz (one quarter of the sample rate). Delay memory is 8-bit in 256-byte pages with a shared 8-bit write pointer, and the arithmetic is 8-bit saturating. It is hand-written AVR assembly at 177 cycles per tick.

Numerical behaviour, verified in the simulator:
- Products are truncated toward zero, and the allpass halving rounds toward zero, so tails decay to true silence.
- Floor rounding left a DC fixed point at −9. Round-to-nearest left a ±6 limit cycle.

Known limitation: 8-bit memory gives about 42 dB of range, so tails end at about −40 dB.

Upgrade path:
- **µ-law (companded) 8-bit storage** in the loop gives float-like tails (measured in the models) but costs ~700 cycles/tick with 16-bit loop math; only affordable with CPU freed elsewhere or on an ATmega1284P.
- **2 KB of memory** for a bigger, denser space.

## Not possible / out of scope

- Stereo: there is only one PWM audio path.
- A reverb after the filter or VCA: it would need a hardware modification.
- Polyphony.

## Stages

1. ✓ Skeleton: engine, mixer, reverb, editor, panel; measured in the simulator.
2. ✓ CPU pass (ISR, output path, sub, shaper table, naive low notes) and the band-limited wavetable oscillator plus the table generator; browser emulator page.
3. ✓ Modulation matrix, LFOs, bigger/darker reverb. 3.1 ✓ real-time browser build (wasm) and twin/bit-exact tests. 3.2 ✓ MI-style reverb.
4. Voice polish: snappier envelopes (higher control rate), smoothing for the digital VCA steps, µ-law reverb, 2 KB reverb.
5. UI: patch storage and browser, names, soft-takeover, `!` indicator, MIDI CC map.
6. Patch bank of aggressive basses plus wavetable leads and textures, voiced in the emulator and then finished on hardware.

## SHRUTHI X 1.2

David asked for: a YAM-style settings page (MIDI channel, MIDI thru), LEDs that match the buttons as on YAM (OSC1 one LED, OSC2 the other, OSC3 both), saving custom patches from the preset page, no category prefixes in preset names (category in capitals above the name instead), and the emulator's LEDs laid out as on the Shruthi.

Done: see UI (v1.2) above. VERB moved from button 6 to button 5 so that button 6 is the load/save button with its write LED, as on YAM. The write LED no longer doubles as a gate indicator. Duplicate names after removing prefixes: B-Sync stays Sync, L-Sync became SyncLead; also Crystal, Strings, SyncWave now that names have 8 characters free.

Verified: host UI test (`make -C host ui_test`: LEDs, LOAD/SAVE, EEPROM contents, program change to user slots, channel filter, settings and slots across a power cycle, pot pick-up), page test (`web/savetest.mjs`: LEDs, save with a renamed patch, user list, reload persistence), bit-exact AVR vs host on all scenarios (EEPROM formatting at boot included), CPU unchanged (heaviest 19.0k of 20.48k, 0 glitches), stack headroom ~220 B. Flash 64.0 of 64.5 KB: about 0.45 KB left. Not tested anywhere yet: MIDI thru output on the UART (the simulator runs do not capture TX) and the real EEPROM.

## SHRUTHI X 1.3

David asked for 50 or 80 user slots, as YAM had lots of room. YAM keeps 16 patches in the processor's EEPROM and 64 in the Shruthi-1's external 24LC64; 1.3 does the same with 24 + 56 = 80 slots (see Storage above). U01-U24 saved under 1.2 stay where they are.

## SHRUTHI X 1.4

David still found the big page-name font hard to read and sent a reference ("digital display type": square pixel letters drawn as horizontal bars). Three options were rendered at the LCD's real dot geometry: A scanline (1 cell wide, bars on alternate dot rows), B solid (same letters, rows doubled), C wide (2 cells wide, top row). He chose **B**.

Page names: a 5 x 7 pixel font with every row doubled, one character wide and both rows tall, centred with a blank cell between letters (OSC1 takes columns 4-10). The 8 custom characters form 4 pairs (top and bottom half of a letter), so names stay at 4 letters. A page's letters are loaded into the LCD when it opens, through the LCD output queue (~35 ms per letter; letters already loaded are kept, so OSC1 -> OSC2 loads one letter); a letter still loading shows blank. The splash X is the same font (column 11). Boot is ~0.4 s quicker (16 CGRAM bytes written at power-on instead of 64). Verified: host UI test (font, centring, CGRAM contents), `sim/fw_driver LCDSIM=1` (decodes the AVR's LCD pins: the queued CGRAM writes and the text after them land correctly), bit-exact, emulator screenshots of every page name. Flash 64.39 of 64.5 KB.

**Found while testing 1.4 (not caused by it):** the stress-test scenarios that set a patch by NRPN from 600 ms (`sim/scenarios/bass/t_*`) lost their first messages on 1.0-1.3, whose boot took ~0.7 s (the MIDI ring is 32 bytes), so they measured a lighter patch than intended. With 1.4's faster boot they play as written, and the two heaviest (t_sync_r_hi: three synced oscillators high up with reverb; t_mod_wt_top) now show buffer underruns: pb_avg ~20.2k / 19.7k against the 20.48k budget. Shifted 0.8 s later, 1.3 shows the same (t_sync_r_hi 183 underruns) while stage 3.2 stayed at 0 (pb_avg 20.09k), so SHRUTHI X 1.0-1.3 added ~150-500 cycles per block on these patches. All 34 factory presets stay below budget with 0 underruns (heaviest p26_hi 19.0k peak). Open item: win back those cycles, or shed reverb earlier under overload.

## SHRUTHI X 1.5

David asked for MIDI CC control like YAM's, the audio input working (external audio through the reverb and the Polivoks filter), and a preset with the oscillators off that only passes the audio input with the filter modulated.

**Hardware fact that shapes this:** the Shruthi-1's audio input is mixed into the filter board in analog, after the DAC (the filter board holds "the VCF, VCA, input mixer and the output stage"; the Polivoks page: "the signal from the oscillators and external input are mixed together"). No ADC sees it, so it reaches the Polivoks filter and the VCA but cannot reach the digital reverb, drive, fold or crusher. What the firmware controls is the VCA (gating) and the filter (cutoff/resonance/mode).

**Audio input:** new modulation destination `aud` (DST_AUDIO, after DST_REVERB; old patches unaffected). The slots routed to `aud` set how far the analog VCA opens (largest slot wins; depth/polarity as for `vca`; full amount x full source = 255). With any `aud` slot, the analog VCA follows it and the amp envelope moves to the digital side: through the reverb path when the reverb is on, otherwise as a multiplier on the mixer gains (osc 1-3, sub, noise; per block). Without `aud`: as before, the VCA follows the envelope (input gated by notes) or stays open in reverb patches.

**AudioIn preset** (category EXT, program 33; Init moves to 34, user slots to programs 35-114): oscillators off, sub and noise 0, cutoff 48, resonance 88, LP; mod slots ofs→aud +63, LFO 1 (tri, rate 34)→cut +24, LFO 2→LFO 1 rate +14, wheel→cut +30, aftertouch→res +30. Cutoff sweeps about 32..223 (of 255).

**MIDI CC:** `Editor::ControlChange`, table `cc_map` in `bass/editor.cc`: one controller per parameter of pages OSC1..VERB (56 bytes, 0 = none) plus aliases (74 cutoff, 71 resonance, 73 amp attack, 72 amp release, 5 glide). Scaled like a pot over the parameter's range; redraws if that page is shown. YAM numbers where the parameter exists (osc 1/2 20-27, sub 30, noise 31, sub shape 23, operator 28, cutoff 14/74, resonance 15/71, filter env 102, filter env ADSR 104-107, amp ADSR 108-111, LFO 112/113/116/117, glide 84/5, legato 68, filter mode 85); new: osc 3 16-19, osc 1 detune 40, levels 41-43, osc 3 sync 44, dirt 45-48, filter gain 49, decimate 50, pitch env 51-52, reverb 91-93 (CC91 is the GM reverb send). Receive only (no CC out on pot moves: it would need a TX queue).

**Emulator:** an emulated audio input (beat, chord, noise or the user's audio file, looping, with a level) summed into the analog filter model before the filter, as on the hardware; a MIDI CC card.

**Flash and RAM:** 64.43 of 64.5 KB. Made room with a table-driven `FormatValue` (-~170 B), the unused 256-byte alignment of `soft_clip` (-160 B; only the shaper rebuild reads it), `Engine::Init` relying on .bss (long press now loads the Init preset) and a shorter settings check. RAM: panel event queue 16 → 8 (stack headroom back to ~147 B in the worst stress scenario).

Verified: host UI test (CCs incl. aliases and signed ranges, AudioIn: oscillators off, VCA 255 with no note, cutoff sweep; Sub keeps the VCA closed), AVR in simavr (CC74/CC16 change the patch bytes; AudioIn holds `vca_` at 255 with no note), bit-exact, twins, external EEPROM test, page tests (audio input audible through AudioIn with no keys, silent behind Sub), CPU (factory presets +~90 cycles at most, p26_hi 19.1k peak, 0 underruns).

## SHRUTHI X 1.6

David asked for a chorus and for more interesting sounds from what is already there; he agreed to drop the digital and glass wavetables to free flash.

**Wavetables:** 8 tables (shapes 13-20: wanl whrm wvoc wmtl wfld wsyn wres wstr); removing `wdig` and `wgls` freed 7.2 KB (flash 64.43 → 57.2 KB before the new code). Shapes after wfld moved down: user patches saved with shapes 18-22 need their shape re-selected (21-22 now read as off). Factory presets remapped (PPG harmonic, Evolve harmonic, Crystal metal).

**Polivoks modes:** `filter_mode` 0-7 = bit 0 BP, bit 1 overdrive, bit 2 FM feedback (names `lp bp lpOD bpOD lpFM bpFM lpOF bpOF`). The board's routing byte (panel shift register) is `(BP ? 0 : 4) | (OD ? 0 : 2) | (FM ? 0 : 1)`: bits 1/0 are active-low, as in YAM, so 1.5 and earlier sent both extras off. Old patches (0/1) are unchanged. Emulator: overdrive = tanh(4x)·0.6 on the filter input; FM = cutoff × 2^(2.5 · band-pass state), coefficients per sample.

**Effects:** the reverb's 2 KB holds one of four effects (type in the high nibble of byte 81, so the patch stays 82 bytes and the EEPROM layout is unchanged; old patches have 0 = reverb). The editor maps two virtual offsets onto byte 81 (`kOfsBits` 0xf3, `kOfsFxType` 0xf4); the DIRT `bit` knob and CC48 change only the low nibble. A type change (or switching the effect on) clears the memory one page per block, as for the reverb. All four apply the amp envelope digitally (the analog VCA stays open), as the reverb does.
- Chorus / flanger (`bass/fx.{h,cc}`): full rate, one circular line of 2048 int8 samples (52 ms). Triangle LFO per block (`phase += 3 + p1²/32`, 0.06-7.6 Hz); chorus delay 196 + tri·p2/64 samples (5-18 ms), no feedback; flanger 4 + tri·196/256 samples (0.1-5 ms), feedback p2·15/8 (max 238/256). The delay (10.6) moves to its target over the block: the read position advances 1 − step per sample (8.8, exact, no drift), linear interpolation between line[ri] and line[ri+1]. Write: sat(x + d·fb/256). Out: sat(sat(x + d·h/256) − x·h/256), h = mix (0..254)/2, so full mix is an even blend. The 40-sample loop is AVR asm (`bass_fx_mod`, ~55 cycles/sample, all multiplies `mulsu`) with a C twin; twin test `host/test/twin_fx.cc` (random line, inputs, advances across the wrap, all feedback and wet values).
- Echo: at the reverb's 3.92 kHz tick on the group average, line 2048 ticks (522 ms); time 64 + 15·p1 ticks (16-502 ms), moving one tick per block toward a new setting (pitch bend on time changes; a fresh line starts at the set time); feedback through a one-pole lowpass (k = 1/2), p2·15/8. Output through the reverb's wet interpolation (`WetGroup`). Plain C.
- Shedding (overload guard): chorus/flanger output dry for that block; echo holds its wet value like the reverb.

**CPU** (pb_avg / pb_max per block, of 20,480): t_wt3x_cho_hi 18.8k / 19.4k, t_wt3x_cho_top 19.2k / 19.8k, flanger the same, echo 16.9k / 17.1k (reverb on the same patch: 18.3k / 18.7k). The stress scenarios that overloaded in 1.5 still do; t_sqr3_r_top, already over budget at its peak in 1.5 (20.85k, 0 glitches), now shows 2 glitches at a 21.0k peak with the same average (20.05k).

**Presets:** 44 (12 BASS, 13 LEAD, 11 PAD, 6 PERC, AudioIn = 42, Init = 43; user slots are programs 44-123): Drive (lpOD), Liquid (chorus), Howl (bpFM), Jet (flanger), Dub (echo, wheel → echo level), Siren (echo, LFO on pitch), Ensemble (chorus), Flange (flanger), DubStab (echo).

**Flash and RAM:** 58.7 of 64.5 KB. RAM +8 B (fx state); stack headroom unchanged (`min_sp` 0x108b in every effect scenario).

Verified: host UI test (FX page labels per type, CC94/CC48 sharing byte 81, all four effects audible, PVK CC85 → routing byte), twins (twin_fx identical), bit-exact on three new effect scenarios (t_wt3x_cho_hi, t_wt3x_flg_top, t_wt3x_ech_hi), ext_test (U25 = program 68), page tests (savetest, rttest, aintest, new fxtest: each new preset audible, filter-mode indicator, FX page).
