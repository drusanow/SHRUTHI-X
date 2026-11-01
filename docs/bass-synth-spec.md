# Shruthi BASS — firmware spec

A from-scratch mono synth firmware for the Shruthi-1 with the Polivoks board. It has:

- three full oscillators
- detailed wavetables for non-bass sounds
- drive and fold
- a dense reverb

It has no sequencer, no arpeggiator and no other engines.

It reuses YAM's proven hardware layer and the oscillator code. Everything else is new and lives in `firmware/bass/`. It is flashed the same way as YAM, through the same bootloader, and you can always go back to YAM.

**Status:**
- **Stage 1 is done.** The skeleton runs in the simulator: MIDI notes drive three oscillators, sub, mixer, drive/fold, reverb and the Polivoks CVs.
- **It has not been tested on hardware.**
- **Stage 2 (CPU and oscillators) is next.**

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

## Patch (56 bytes, NRPN number = byte offset)

| Offsets | Fields |
|---|---|
| 0–14 | 3 × osc: shape, param, range (±24 semitones), detune (±64 ≈ ±50 cents), level |
| 15–17 | sub level, sub shape (square, triangle or pulse, at −1 or −2 octaves), noise |
| 18–19 | drive (1–16×), fold (1–9×) |
| 20–24 | cutoff, resonance, filter env amount (±63), keytrack, Polivoks mode (LP/BP) |
| 25–32 | amp ADSR, filter ADSR |
| 33–36 | pitch env (±63 → ±31 semitones, for punch), pitch decay, glide, legato |
| 37–41 | LFO rate, shape (tri/saw/square/S&H), → pitch, → osc params (PWM / wavetable scan), → cutoff |
| 42–44 | velocity → cutoff, velocity → drive, velocity → amp |
| 45–47 | reverb mix (0 = off, analog VCA), decay, damping |
| 48–55 | name |

## UI

Each of the six buttons is a page group. Pressing a button again steps through that group's pages. The pots edit the four parameters shown on screen. The encoder nudges the focused parameter, which is the last pot moved. Click moves the focus; a long press loads the init patch.

| Button | Pages |
|---|---|
| 1 | osc 1 · osc 2 · osc 3 (shape, param, range, detune) |
| 2 | mix (3 levels + sub) · dirt (noise, drive, fold, sub shape) |
| 3 | filter (cutoff, resonance, env, keytrack) · filt 2 (LP/BP, velocity→cutoff, LFO→cutoff, velocity→amp) |
| 4 | amp env · filter env · pitch (pitch env, decay, glide, legato) |
| 5 | lfo · velocity |
| 6 | reverb (mix, decay, damping, drive) · dirt 2 · patch (performance page) |

Still to do in stage 4: patch save/load in EEPROM, patch names, the patch browser, and pot soft-takeover.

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

## Reverb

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
- **µ-law (companded) 8-bit storage** gives about 12-bit dynamic range, for smoother and longer tails. Cost is about 2 table lookups per access, roughly +40% reverb CPU.
- **2 KB of memory** for a bigger, denser space.

## Not possible / out of scope

- Stereo: there is only one PWM audio path.
- A reverb after the filter or VCA: it would need a hardware modification.
- Polyphony.

## Stages

1. ✓ Skeleton: engine, mixer, reverb, editor, panel; measured in the simulator.
2. CPU pass (ISR, output path, sub) and the new band-limited wavetable oscillator plus the table generator.
3. Voice polish: snappier envelopes (higher control rate), smoothing for the digital VCA steps, µ-law reverb, 2 KB reverb.
4. UI: patch storage and browser, names, soft-takeover, `!` indicator, MIDI CC map.
5. Patch bank of aggressive basses plus wavetable leads and textures, voiced in the emulator and then finished on hardware.
