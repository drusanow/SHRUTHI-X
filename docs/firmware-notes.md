# Shruthi-1 firmware: YAM 0.05 + Braids-style oscillators + drive/fold

`shruthi1_YAM0.05_braids1.syx` is a modified build of bjoeri's **YAM 0.05**. It adds:

- seven new oscillator modes, rewritten from Braids ideas for the Shruthi's 8-bit chip
- a wavefolder and a soft-clip drive stage that sit before the filter board

Patch format, system settings and everything else from YAM are unchanged.

> **Status:** this build has not been tested on real Shruthi hardware yet. It was checked by running the complete firmware in an ATmega644p simulator (simavr): boot, MIDI and NRPN handling, audio output, CPU load, audio buffer underruns and stack depth. It was compared against the official YAM 0.05 binary in the same simulator. See "Testing" below.

## Installing

Install it the same way as YAM or an official update.

1. Start the Shruthi in firmware-update (bootloader) mode.
2. Send the `.syx` file with a SysEx tool. Leave at least 250 ms between packets.
3. To go back, flash YAM 0.05 or official 1.02 the same way.

Your existing patches load unchanged. A patch that uses a new mode, or a drive/fold modulation, won't play correctly on stock YAM or 1.02.

## New oscillator modes

The new modes sit in the shape list right after `triang`. Each one is no heavier on the CPU than the heaviest stock mode (`hpzpulse`).

| Name | What it is | Parameter knob |
|---|---|---|
| `morph` | Continuous triangle → saw → pulse → square morph. Edges are never sharper than 2 samples, so it aliases little and has slightly rounded, analog-style edges on low notes. | 0 = triangle, 63 = saw, 64–127 = pulse widening to square |
| `synsaw` | Hard-sync saw with polyBLEP anti-aliasing on the slave's edges and the reset (plain sync above about G6). | slave pitch 1×–9× |
| `synsqr` | Hard-sync square, same as above (plain sync above about G5). | slave pitch 1×–9× |
| `sinfld` | Smooth sine wavefolder, Buchla/Serge style: sin(gain·sin). | fold amount (1×–9×) |
| `3saw` | Three saws. | 0–31: unison detune. 32–127: 12 chords (8 steps each): oct, 5th+oct, oct+5th, sus4, minor, major, m7, maj7, sus2, dim, aug, m-add9 |
| `3sqr` | Three squares, same controls as `3saw`. | as `3saw` |
| `vosim` | VOSIM: decaying raised-cosine pulses whose formant stays fixed in Hz, so it sounds vocal and nasal as you play. | formant, about 200 Hz–3 kHz |

`3saw` and `3sqr` don't use band-limiting, the same as the stock `pad` and `qpwm`. They're meant for bass and stabs going into the filter.

## Drive and fold (into the Polivoks)

The modulation matrix has two new destinations: **`drv`/`drive`** and **`fld`/`fold`**. The signal goes oscillators → mixer (+ sub + noise) → **fold → drive** → filter board.

- **Fixed amount:** add a matrix row with source `ofs` (a constant), destination `drive` or `fold`, and set the depth with the amount.
- **Movement:** use `env1`, `env2`, an LFO, velocity or a CC as the source instead. Fold swept by an envelope is the classic west-coast "pluck".
- **Fold** reflects the waveform back into range, from 1× to 9× gain. Low settings add bright overtones; high settings sound metallic.
- **Drive** is a cubic soft clipper from 1× to 16× gain. It has a gentle taper: amounts up to about 15 are subtle, and 40 or more is heavy saturation. On top of this you still have the Polivoks board's own analog **Overdrive** switch on its filter page.

## CPU use: the `!` on the LCD

The firmware shows `!` when it can't keep up (an audio buffer underrun). This is what the simulation showed:

| Patch | Result |
|---|---|
| Any two oscillators, including the new ones, plus sub and noise | Fine |
| Drive or fold, with one new oscillator and a simple second oscillator (saw, square, triangle) | Fine |
| Drive **and** fold, with **two** complex oscillators (sync, morph, fold, 3saw, fm…), plus sub **and** noise | Overloads |

If you see `!`, set osc 2 to a simple shape, turn noise off, or use only one of drive/fold. The stock YAM binary overloads in the same simulator with two `hpzpulse` oscillators plus sub and noise; this build doesn't.

## What was removed

To make room in flash, wavetable **13 ("female")** was removed.

- Patches that used it now play `fmtvoc`.
- `wavquence` now steps through 111 waves instead of 127.

Nothing else was removed.

## Delay and reverb

These aren't possible on this hardware. The ATmega644p has 4 KB of RAM, and about 270 bytes are free, so there's no room for even a short delay buffer. The digital signal also runs *before* the analog filter and VCA, so echoes would be cut off whenever a note ends. Use a pedal or other external effect after the Shruthi.

## Build notes (for anyone rebuilding)

The original YAM was built with avr-gcc 4.3.3 (WinAVR). Building it with a modern avr-gcc (7.3) needed some fixes. All of them are in the included patches:

- **`-fno-toplevel-reorder` is essential.** Part.cc reaches `patch_`, the sequencer settings and the system settings through one byte array, which assumes those variables sit in RAM in source order. GCC 7 reverses them, so every knob edit and NRPN writes to the wrong memory.
- Fixed asm constraint bugs in `avrlib/op.h`: `ldi`/`andi` used with `"=r"`, and asm that read uninitialized outputs. Some helpers were rewritten in C.
- Forced inlining of the hot math, ring-buffer and SPI helpers.
- Oscillators use register-local sync pointers (`UPDATE_PHASE_MORE_REGISTERS`).
- Cheaper osc mixer and sub-oscillator loops.
- `resources.cc`/`.h` were edited directly (new strings, wavetable 13 removed), because the Python 2 resource generators don't run on Python 3. `strings.py` was updated to match.

Files:

- `yam_braids_shruthi.patch`: apply on top of `github.com/bjoeri/shruthi-1` (commit 041a94a).
- `yam_braids_avrlib.patch`: apply on top of `pichenettes/avril` at the commit pinned by that repo.

Flash used: 63,088 of 64,512 bytes (the bootloader starts at 0xFC00). RAM: 3,819 of 4,096 bytes.

## Testing

All of this was done in the simulator, not on hardware.

- **CPU per oscillator** (cycles per 40-sample block, worst case over notes C1–C8 and the full parameter range): `hpzpulse` (stock heaviest) 4968, `morph` 4310, `synsaw` 4552, `synsqr` 4626, `sinfld` 3612, `3saw` 3305, `3sqr` 2947, `vosim` 2931.
- **Whole firmware, saw + saw patch:** audio DSP takes 10.8k cycles per block, against 12.5k for the official YAM 0.05 binary.
- **Stack:** at least 132 bytes free in the worst tested case (the official binary had 175).
- **Output:** each mode's waveform and spectrum was checked by capturing the firmware's PWM audio output from the simulator. The capture is in `new_modes_preview.wav`.
- **`.syx` format:** the packer reproduces the official YAM `.syx` byte for byte from its `.hex`, and this `.syx` decodes back to the exact firmware image.

## `new_modes_preview.wav`

This is the raw 8-bit digital output, captured from the simulated firmware **before** the Polivoks filter and VCA. On the real synth everything goes through the analog filter, so it will sound warmer. The time of each clip is in `preview_timeline.txt`.

Credits: Shruthi-1 and Braids by Olivier Gillet (Mutable Instruments); YAM by bjoeri. GPL-3.0.
