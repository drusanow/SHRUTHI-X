# Roadmap

## Done (braids1, sim-verified, not yet hardware-verified)

- 7 Braids-style oscillator modes: `morph`, `synsaw`, `synsqr`, `sinfld`, `3saw`, `3sqr`, `vosim`
- Drive (soft clip, 1–16×) and fold (1–9×) before the filter board, as mod-matrix destinations
- Optional fast-PWM carrier build (carrier residue −41.5 → −61.1 dB)
- Builds reproducibly with avr-gcc 7.3; simavr harness; browser emulator with A/B
- Wavetable 13 removed for flash

## Open questions

- Does the browser emulator now produce sound for David? (v3 page: integer rate 39216, resume-on-interaction, status chip.)
- First hardware flash: bootloader entry switch, any `!` (underrun) on real patches, fast-PWM build behaviour with the Polivoks.

## Shruthi BASS (new firmware) — in progress

Decided with David: rewrite as a bass synth — **3 fully featured oscillators, detailed wavetables for non-bass sounds, dense reverb**; no sequencer/arp/other engines. Spec, measured budgets and stages: `docs/bass-synth-spec.md`.

- Stage 1 ✓ (sim-verified): skeleton engine/editor/panel, asm mixer, asm reverb (177 cyc/tick, tails decay to silence), 37 KB flash, 2.2 KB RAM.
- Stage 2 ✓ (sim-verified): asm ISR + own buffers, asm mixer with RAM shaper table (fold/drive free per sample), asm sub, naive saw/square below C3, 6 band-limited wavetables (generator + asm oscillator). All tested combinations fit (worst: sync at C6, 20.3k). Flash 55.2 KB. Emulator page `web/shruthi-bass.html`.
- Stage 3 ✓ (sim-verified): Shruthi-style 8-slot modulation matrix + 2 LFOs (patch v2), bigger/darker reverb (1/8 rate, 1.5 kB, ~2.2 s tails), MIDI on RX interrupt, asm reverb output. Emulator ~2x faster (fastTimers) and streamed audio (fixes stutter), offline riff render.
- Stage 3.1 ✓: real-time browser page: the bass firmware's own source compiled to WebAssembly (C twins for all asm), running in an AudioWorklet; bit-exact with the AVR build on every scenario (`make bass-bitexact`). The twin test found and fixed a register-aliasing bug in the asm reverb input (`VcaGroup`).
- Stage 3.2 ✓: reverb rebuilt after Mutable Instruments' (Clouds/Rings/Elements): 4 diffusers + figure-of-eight loop, 470 ms, LFO-smeared, rounded arithmetic so tails fade instead of collapsing (2-3x longer), fixed RAM map, overload guard. Sim-verified.
- SHRUTHI X 1.0 ✓ (sim-verified): renamed; oscillator operators (ring, xor, hard/soft sync, osc 3 sync); Polivoks drive section (6 curves, level into the filter, bits, decimate); 30 factory presets with B-/L-/P-/D- prefixes, LOAD page + Program Change; full-screen page names; boot splash.
- Next: stage 4 (patch storage/browser, names, soft-takeover, CC map); then snappier envelopes, µ-law reverb memory.

## Earlier plan (YAM-based): new sounds, waveforms, UI

Agreed direction: firmware first, then a patch bank designed for it. Deliver one firmware `.syx` + one patch-bank `.syx`, both loadable in the emulator first.

### 1. Free flash (~1.4 KB free now)
- Candidates to drop: vocal/organ wavetables (≈129 B per wave in `wav_res_waves`), possibly the oldsaw tables (6 × 257 B).
- Remap wavetable definitions and alias removed ones (same technique as WT13 → WT14) so old patches still load.

### 2. New aggressive waveforms (algorithmic → cheap in flash, must be ≤ hpzpulse CPU)
- PWM-saw ("sawpulse", JP-8000 style)
- hard-clipped saw stack
- ring-mod "metal"
- decimated / bit-reduced saw
- sync + fold combo
- Append to the waveform enum after `VOSIM`; add to `oscillator_shape_map`.

### 3. UI (editor.cc / parameter.cc)
- Dedicated **FX page**: drive, fold, and their mod amounts on the 4 pots (replaces the `ofs → drive` matrix trick; needs patch storage for the two amounts — check spare bytes in `Patch` before adding).
- Shape list grouped: analog-style shapes first, digital/wavetable last; clearer names.
- Trim unused pages.
- Each page/label costs flash — budget against step 1.

### 4. Patch bank
- Patches are EEPROM data, sent as SysEx patch dumps (see `Storage` sysex handling). Overwrite all slots; keep a backup of the old bank.
- Init patch: saw → filter, nothing else.
- Categories: basses (synsaw/synsqr/morph + sub + drive + Polivoks overdrive), leads (env-swept sync, 3saw unison, drive into resonance), plucks/perc (env-swept fold, vosim, ring/xor/bits), pads/texture.
- Voice in the emulator, then finalise cutoff/resonance by ear on hardware (the emulator's Polivoks is an approximation).
- Needs from David: reference sounds/synths (Moog bass, Reese, acid, hoover…?).

### Hardware escape hatch
ATmega1284P swap: 128 KB flash / 16 KB RAM, near drop-in. Removes the flash trades and would allow a short delay buffer.
