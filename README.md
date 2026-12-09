# SHRUTHI X

**Alternative firmware for the Mutable Instruments Shruthi-1 that turns it into a three-oscillator wavetable bass and lead synth with a Polivoks filter.**

SHRUTHI X is a complete rewrite of the Shruthi's sound engine, built on the Shruthi/YAM code base. The digital side is new: three oscillators with eight band-limited wavetables, oscillator sync and ring modulation, a drive and wavefolding stage, a bit crusher, a modulation matrix, and a dense reverb modelled on Mutable Instruments' later modules or a chorus, flanger or echo. The analog side stays the same: everything runs through the Shruthi's Polivoks filter board and VCA, now with the board's overdrive and FM feedback switches in use.

The result is a mono hybrid synth, roughly a pocket Waldorf Microwave crossed with an Arturia MicroFreak, with the Polivoks filter's aggressive character.

Current version: **1.6**

---

## Features

### Oscillators
- **3 oscillators**, each with level, range (±24 semitones), detune and a shape parameter.
- **12 classic shapes** (plus off): saw, square/PWM, triangle, CS-80 saw, morph, sync saw, sync square, sine fold, triple saw, FM, CZ resonant and VOSIM.
- **8 wavetables**, 16 frames each, band-limited (three mip levels) and crossfaded smoothly as you scan:
  analog, harmonic, vocal, metal, fold, **sync sweep**, **resonant sweep** and **strings**.
- **Sub-oscillator** (square, triangle or pulse, one or two octaves down) and **noise**.

### Oscillator combining
- Oscillator 2 with oscillator 1: **sum, ring modulation, XOR, hard sync, soft sync, ring + sync**.
- Oscillator 3: **off, hard sync or soft sync**.

### Dirt
- **Drive and wavefold** with six curves: cubic, hard clip, tube, rectify, sine fold and fuzz.
- **Bit crusher** (8 down to 1 bit) and **sample-rate reduction** (decimation).

### Filter and amp
- The Shruthi's analog **Polivoks** filter: low-pass or band-pass, cutoff, resonance, envelope amount and keyboard tracking.
- The Polivoks board's two extra switches, unused by earlier SHRUTHI X versions: **overdrive** (the board clips its own input: fat, growling) and **FM feedback** (the filter output sweeps its own cutoff: snarling, vocal, chaotic with resonance). The filter mode offers all eight combinations: `lp bp lpOD bpOD lpFM bpFM lpOF bpOF`.
- A digital **filter gain and drive** stage in front of the filter, for anything from clean to screaming.
- Analog VCA with its own ADSR envelope.

### Modulation
- 2 ADSR envelopes (filter and amp) and a **pitch envelope**, plus glide and legato.
- **2 LFOs**: triangle, sine, square, saw down, saw up and sample & hold.
- **8-slot modulation matrix** in the style of the original Shruthi.
  - Sources: LFO 1 and 2, both envelopes, velocity, note, mod wheel, aftertouch, pitch bend, random, noise and a fixed offset.
  - Destinations: pitch, each oscillator's pitch, shape and level, sub, noise, cutoff, resonance, drive, fold, VCA, LFO rates, effect level and **aud** (how far the VCA opens for the audio input).

### Effects
One effect per patch, chosen on the **FX** page (they share the same 2 KB of memory). The two middle knobs change meaning with the type:
- **Reverb** (`rvb`): a dense hall, modelled on the one in Mutable Instruments' Clouds, Rings and Elements. Decay and damping.
- **Chorus** (`cho`): a 5–18 ms delay swept by a triangle LFO, rate and depth. Full mix is an even dry/wet blend.
- **Flanger** (`flg`): 0.1–5 ms sweep, rate and feedback.
- **Echo** (`ech`): 16–500 ms, time and feedback; each repeat is a little darker, and changing the time while it plays bends the repeats in pitch, like tape.

The output is mono, so the chorus thickens rather than widens.

### Audio input
- The Shruthi-1's audio input is mixed into the Polivoks filter board in analog, so an external source goes through the **Polivoks filter and the VCA**, and can be swept by everything that moves the cutoff (LFOs, envelopes, the mod wheel, MIDI CC).
- Route any modulation source to **aud** to choose how far the VCA opens for the input: `ofs` (constant) → `aud` holds it open with no note playing, an LFO gives tremolo, the amp envelope gates it with your notes. The oscillators then still follow the amp envelope (applied digitally).
- The input joins after the processor, so it **cannot pass through the digital effects, drive, fold or bit crusher**; those only process the oscillators. Without an `aud` slot the input is heard while a note plays, or all the time in patches that use an effect (their VCA stays open for the tails).
- The **AudioIn** preset (category EXT) is set up for this: all oscillators off, the VCA held open, a resonant low-pass swept by LFO 1 (whose rate drifts with LFO 2), the mod wheel opening the filter and aftertouch adding resonance.

### MIDI CC
- Every parameter on the sound pages can be set by MIDI CC, using **YAM's controller numbers** wherever YAM has the same parameter, so a YAM controller template mostly carries over. Values are scaled over the parameter's range, like turning its knob. See the table under [MIDI implementation](#midi-implementation).

### Presets and storage
- **44 factory presets** in five categories: 12 BASS, 13 LEAD, 11 PAD, 6 PERC and 1 EXT (audio input), plus Init.
- **80 user slots**:
  - U01–U24 are stored in the processor's EEPROM.
  - U25–U80 are stored in the Shruthi-1's external 24LC64 EEPROM, the same chip YAM uses.
- Patch names are 8 characters and editable on the SAVE page.

### Interface
- **Big page names**: when you change page, its name appears full screen for half a second in a tall pixel font.
- **YAM-style LEDs**:
  - The two LEDs over the OSC button show OSC1, OSC2 or OSC3 (left, right, both).
  - The two over the filter button show FILT or PVK.
  - Every other button lights its own LED.
- **Settings pages**: MIDI channel, MIDI thru, program change receive, pitch-bend range, fine tune, octave transpose and pot pick-up mode.
- Power-on splash animation.

---

## Requirements

- A **Mutable Instruments Shruthi-1** (digital board with ATmega644p) with the **Polivoks filter board**. Other filter boards will run the firmware, but the filter controls are mapped for the Polivoks (cutoff, resonance, LP/BP, overdrive, FM).
- The external **24LC64 EEPROM** for user slots U25–U80. Without it, those slots show "(n/a)" and everything else works.
- A MIDI interface and a SysEx utility to install it, for example SysEx Librarian (Mac) or MIDI-OX (Windows).

---

## Installing

1. Download `releases/shruthi_x_v1.6.syx`.
2. Set your SysEx utility to wait **250 ms between messages**.
   - SysEx Librarian: Preferences → Transmit.
   - MIDI-OX: SysEx → Configure → "Delay after F7".
3. Turn the Shruthi off. Hold the **leftmost button** and power it on to enter the bootloader.
4. Send the `.syx` file to the Shruthi's MIDI IN. It takes a minute or two, and the Shruthi restarts when the transfer finishes.
5. If the transfer stops partway, nothing is broken (the bootloader is never overwritten). Start again from step 3 with a longer delay, around 400–500 ms.

If you have an AVR programmer, you can flash `releases/shruthi_x_v1.6.hex` over the ISP header instead.

> **Note:** the first time SHRUTHI X starts, it formats both the processor's EEPROM and the external EEPROM for its own layout. **This erases YAM patches, sequences and settings.** Back them up with a SysEx dump from YAM first if you want to keep them.

**Try it before flashing:** open `releases/shruthi-x-emulator.html` in Chrome or Firefox. It runs the same engine code, compiled to WebAssembly, with a clickable panel, a keyboard, all the presets and an emulated audio input (test sources or your own audio file).

---

## Using it

Six buttons, six page groups. Pressing a button again steps to the next page in its group. The four pots always edit the four parameters named on the top line of the LCD. The encoder nudges the last parameter you touched; a click moves to the next one, and a long press loads the Init patch.

| Button | LEDs | Pages and their four parameters |
|---|---|---|
| 1 osc | 1 / 2 / both | **OSC1, OSC2, OSC3**: shape, shape parameter, range, detune |
| 2 mix | 3 | **MIX**: levels of osc 1, 2, 3 and sub · **OPS**: osc 2 operator, osc 3 sync, noise, sub shape · **DIRT**: drive, fold, curve, bits |
| 3 filter | 4 / 5 | **FILT**: cutoff, resonance, envelope amount, key tracking · **PVK**: filter mode (LP/BP, overdrive, FM), filter gain, drive, decimation |
| 4 env | 6 | **AMP**: ADSR · **FENV**: ADSR · **PTCH**: pitch envelope, pitch decay, glide, legato |
| 5 mod | mode | **LFO**: rate and shape ×2 · **MOD**: source, destination, amount, slot · **FX**: mix, two effect parameters (labels follow the type), type |
| 6 load/save | write | **LOAD** · **SAVE** · **MIDI** · **SET** |

**LOAD:** turn any pot or the encoder to browse factory presets, shown with their category (BASS, LEAD, PAD, PERC) above the name, then the user slots (USER, U01–U80). Click to load.

**SAVE:** press load/save again while on LOAD. The write LED blinks.
1. Pot 1 picks the user slot. The screen shows whether it is `new` or `used`.
2. Pot 2 moves the cursor through the name.
3. Pot 3 or the encoder changes the letter.
4. Click to save. Pressing load/save again leaves without saving.

**MIDI:**
- `chn`: receive channel (omni or 1–16).
- `out`: off or soft thru.
- `prg`: program change receive.
- `bnd`: pitch-bend range, 1–12 semitones.

**SET:**
- `tun`: fine tune (±half a semitone).
- `oct`: transpose ±2 octaves.
- `pot`: `jmp` (values jump to the pot) or `snp` (a value only follows the pot once the pot passes it).

### MIDI implementation
- Notes (mono, last-note priority) with velocity, pitch bend, mod wheel (CC1) and channel aftertouch, which are all also modulation sources.
- **Program Change**: 0–43 select factory presets, 44–123 select user slots U01–U80.
- **Control Change** (receive), on the MIDI page's channel:

| Section | Controllers |
|---|---|
| Osc 1 | 20 shape · 21 shape parameter · 22 range · 40 detune |
| Osc 2 | 24 shape · 25 shape parameter · 26 range · 27 detune |
| Osc 3 | 16 shape · 17 shape parameter · 18 range · 19 detune |
| Mix | 41 / 42 / 43 osc 1 / 2 / 3 level · 30 sub level · 31 noise · 23 sub shape |
| Operators, dirt | 28 osc 2 operator · 44 osc 3 sync · 45 drive · 46 fold · 47 curve · 48 bits |
| Filter | 14 or 74 cutoff · 15 or 71 resonance · 102 envelope amount · 103 key tracking · 85 filter mode · 49 filter gain · 50 decimation |
| Envelopes | 104–107 filter attack, decay, sustain, release · 108–111 amp ADSR (also 73 attack, 72 release) |
| Pitch | 51 pitch envelope · 52 pitch decay · 84 or 5 glide · 68 legato |
| LFOs | 113 LFO 1 rate · 112 LFO 1 shape · 117 LFO 2 rate · 116 LFO 2 shape |
| Effect | 91 mix · 92 decay / rate / time · 93 damping / depth / feedback · 94 type |
| Performance | 1 mod wheel |

  YAM's numbers are used for osc 1 and 2, sub, noise, cutoff, resonance, filter envelope, both envelopes, the LFOs, glide, legato and filter mode; the others use free controllers. The modulation matrix is not on CCs (use NRPN).
- **NRPN** editing of every patch byte, as on YAM: CC99 = 0, CC98 = byte offset, CC6 = 1 for values above 127, CC38 = value.
- All Notes Off.
- Optional soft MIDI thru.

### Factory presets

| # | BASS | # | LEAD | # | PAD | # | PERC |
|---|---|---|---|---|---|---|---|
| 0 | Sub | 12 | Metal | 25 | VoxPad | 36 | Kick |
| 1 | Reese | 13 | PPG | 26 | Glass | 37 | Snare |
| 2 | Acid | 14 | SyncLead | 27 | Warm | 38 | Hat |
| 3 | Punch | 15 | Bell | 28 | Choir | 39 | Tom |
| 4 | Growl | 16 | Scream | 29 | Dark | 40 | Zap |
| 5 | Hall | 17 | Hoover | 30 | Evolve | 41 | DubStab |
| 6 | Sync | 18 | Square | 31 | Sweep |  |  |
| 7 | Ring | 19 | Reso | 32 | Strings |  |  |
| 8 | Tube | 20 | SyncWave | 33 | Crystal |  |  |
| 9 | Crush | 21 | Howl | 34 | Ensemble |  |  |
| 10 | Drive | 22 | Jet | 35 | Flange |  |  |
| 11 | Liquid | 23 | Dub |  |  |  |  |
|  |  | 24 | Siren |  |  |  |  |

Program 42 is **AudioIn** (EXT, for the audio input) and program 43 is Init.

---

## Building from source

The firmware builds with **avr-gcc 7.3** and GNU make.

```sh
make bass            # firmware -> dist/shruthi1_bass.hex / .syx
make web-bass        # emulator page -> web/shruthi-bass.html (clang with the wasm32 target, see host/Makefile)
```

A Dockerfile with the exact toolchain is included:

```sh
docker build -t shruthi-avr .
docker run --rm -v "$PWD":/work shruthi-avr make bass
```

### Testing

The engine is checked on a simulated ATmega644p (simavr) and against a host build of the same source:

| Command | What it checks |
|---|---|
| `make bass-bitexact` | The host/WebAssembly build produces bit-identical audio to the AVR firmware |
| `make bass-twins` | Every hand-written assembly routine matches its C twin |
| `cd web && node fxtest.mjs` (and `savetest`, `rttest`, `aintest`) | The emulator page: effects, filter modes, saving, real-time audio, audio input |
| `make -C host ui_test && host/ui_test` | Pages, LEDs, LOAD/SAVE, EEPROM layout, MIDI channel, settings and the page-name font |
| `sim/ext_test.sh` | The external EEPROM over I2C: formatting, loading and background saves, with a 24LC64 model |
| `cd sim && bash prof.sh ../dist/shruthi1_bass.elf scenarios/x/p26_hi.txt` | CPU cycles per audio block against the 20,480-cycle budget |

### Repository layout

| Path | Contents |
|---|---|
| `firmware/bass/` | The SHRUTHI X engine, editor, storage and presets |
| `firmware/shruthi/`, `firmware/avrlib/` | Shruthi/YAM and avril code the firmware builds on |
| `tools/bass_presets.py`, `tools/bass_wavetables.py` | Generators for the factory presets and wavetables (edit these, not their outputs) |
| `host/` | Host and WebAssembly build of the engine, plus tests |
| `sim/` | simavr harness, CPU profiler and test scenarios |
| `web/` | Browser emulator source |
| `docs/bass-synth-spec.md` | Full design notes: signal path, CPU and memory budgets, every version's changes |
| `releases/` | Ready-to-flash builds and the emulator page |

The repository also contains the earlier **YAM 0.05 + Braids** firmware this project started from (Braids-style oscillators added to YAM, `releases/shruthi1_YAM0.05_braids1.syx`). See `docs/firmware-notes.md`.

---

## Version history

- **1.6**: chorus, flanger and echo (FX page, CC 94), the Polivoks board's overdrive and FM feedback modes, nine new presets. The digital and glass wavetables were removed to make room, so the sync, resonant and strings tables moved up two places: a saved user patch that used any of those five tables needs its shape re-selected on the OSC page (factory presets are already updated). Program numbers of the user slots moved to 44–123.
- **1.5**: MIDI CC control of every sound parameter (YAM numbering), audio input routing (`aud` modulation destination), the AudioIn preset, and an emulated audio input on the emulator page.
- **1.4**: tall solid pixel font for page names, faster start-up.
- **1.3**: 80 user slots using the external EEPROM.
- **1.2**: MIDI and SET settings pages, YAM-style LEDs, saving your own patches, category headings on LOAD.
- **1.1**: four new wavetables (sync, resonant, strings, glass) and four presets that use them.
- **1.0**: renamed SHRUTHI X; oscillator operators (ring, XOR, hard and soft sync), drive/fold/crush section, 30 presets, splash screen.
- **Stages 1–3**: the new three-oscillator engine, wavetables, modulation matrix, reverb and the real-time browser emulator.

### Known limitations
- Two deliberately extreme test patches (three synced oscillators high up the keyboard with reverb, and three fully modulated wavetables at the top of the range) can overload the processor and crackle. All factory presets run within budget. See `docs/bass-synth-spec.md`.
- Flash: about 58.7 of 64.5 KB used.
- One effect at a time per patch (they share the reverb's memory).
- The audio input reaches only the analog filter and VCA, not the digital effects (see [Audio input](#audio-input)).
- MIDI CC is received only; turning a knob does not send CCs out.

---

## Credits and licence

- **Shruthi-1** hardware and original firmware by **Olivier Gillet / Mutable Instruments**.
- **YAM** firmware by **bjoeri**.
- **SHRUTHI X** by David, developed with Claude.
- The reverb follows the design of Mutable Instruments' Clouds/Rings/Elements reverb.

The firmware is released under the **GNU General Public License v3.0** (see `LICENSE`), like the Shruthi and YAM code it is built on. The Shruthi-1 hardware designs are Mutable Instruments' and are licensed separately (cc-by-sa 3.0).
