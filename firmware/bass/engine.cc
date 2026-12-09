// SHRUTHI X firmware: mono voice engine.

#include "bass/engine.h"
#include "bass/storage.h"

#include <string.h>

#include "avrlib/op.h"
#include "avrlib/random.h"
#include "avrlib/resources_manager.h"
#include "bass/reverb.h"
#include "bass/fx.h"
#include "bass/wavetable_osc.h"
#include "bass/audio_io.h"
#include "bass/presets.h"
#include "shruthi/envelope.h"
#include "shruthi/note_stack.h"
#include "shruthi/oscillator.h"
#include "shruthi/resources.h"

using namespace avrlib;

namespace bass {

static const uint8_t kAudioBlockSize = kBlock;

// Pitch representation: MIDI note << 7 (same as YAM).
static const int16_t kOctave = 12 * 128;
static const int16_t kPitchTableStart = 116 * 128;
static const int16_t kHighestNote = 128 * 128;

// Shapes offered by the bass engine, in UI order.
const prog_uint8_t shape_map[kNumShapes] PROGMEM = {
  shruthi::WAVEFORM_NONE,
  shruthi::WAVEFORM_POLYBLEP_SAW,
  shruthi::WAVEFORM_POLYBLEP_PWM,
  shruthi::WAVEFORM_TRIANGLE,
  shruthi::WAVEFORM_POLYBLEP_CSAW,
  shruthi::WAVEFORM_MORPH,
  shruthi::WAVEFORM_SYNC_SAW,
  shruthi::WAVEFORM_SYNC_SQUARE,
  shruthi::WAVEFORM_SINE_FOLD,
  shruthi::WAVEFORM_TRIPLE_SAW,
  shruthi::WAVEFORM_FM,
  shruthi::WAVEFORM_CZ_RESO_SAW_LP,
  shruthi::WAVEFORM_VOSIM,
  // 13..18: band-limited wavetables (bass/wavetables.cc), rendered by
  // RenderWavetable, not by the YAM oscillator.
};

// Cubic soft-clip curve floor(127.5 (1.5u - 0.5u^3)), u in [-1, 1), as
// signed samples. Only read when the shaper table is rebuilt (not aligned:
// the padding cost flash).
static const prog_int8_t soft_clip[256] PROGMEM = {
  -128, -128, -128, -128, -128, -128, -128, -127, -127, -127, -127, -127, -126, -126, -126, -125,
  -125, -125, -124, -124, -124, -123, -123, -122, -122, -121, -121, -120, -120, -119, -118, -118,
  -117, -116, -116, -115, -114, -114, -113, -112, -111, -110, -110, -109, -108, -107, -106, -105,
  -104, -104, -103, -102, -101, -100, -99, -98, -97, -96, -95, -94, -93, -91, -90, -89,
  -88, -87, -86, -85, -84, -82, -81, -80, -79, -78, -76, -75, -74, -73, -71, -70,
  -69, -68, -66, -65, -64, -62, -61, -60, -58, -57, -56, -54, -53, -51, -50, -49,
  -47, -46, -45, -43, -42, -40, -39, -37, -36, -34, -33, -32, -30, -29, -27, -26,
  -24, -23, -21, -20, -18, -17, -15, -14, -12, -11, -9, -8, -6, -5, -3, -2,
  0, 1, 2, 4, 5, 7, 8, 10, 11, 13, 14, 16, 17, 19, 20, 22,
  23, 25, 26, 28, 29, 31, 32, 33, 35, 36, 38, 39, 41, 42, 44, 45,
  46, 48, 49, 50, 52, 53, 55, 56, 57, 59, 60, 61, 63, 64, 65, 67,
  68, 69, 70, 72, 73, 74, 75, 77, 78, 79, 80, 81, 83, 84, 85, 86,
  87, 88, 89, 90, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103,
  103, 104, 105, 106, 107, 108, 109, 109, 110, 111, 112, 113, 113, 114, 115, 115,
  116, 117, 117, 118, 119, 119, 120, 120, 121, 121, 122, 122, 123, 123, 123, 124,
  124, 124, 125, 125, 125, 126, 126, 126, 126, 126, 127, 127, 127, 127, 127, 127,
};

// 1 for sources that swing around zero (a table: a variable shift is a loop
// on the AVR).
static const prog_uint8_t source_bipolar[SRC_LAST] PROGMEM = {
  1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 1, 0,
};

// The init patch is the last factory preset ("Init", tools/bass_presets.py
// INIT): one copy in flash.

shruthi::Oscillator osc[kNumOsc];
static WavetableState wt_state[kNumOsc];
shruthi::Envelope env_amp;
shruthi::Envelope env_flt;
shruthi::NoteStack note_stack;

/* static */ Patch Engine::patch_;
/* static */ int16_t Engine::pitch_value_;
/* static */ int16_t Engine::pitch_target_;
/* static */ int16_t Engine::pitch_bend_;
/* static */ int16_t Engine::pitch_env_value_;
/* static */ uint8_t Engine::velocity_;
/* static */ uint8_t Engine::gate_;
/* static */ uint16_t Engine::lfo_phase_[kNumLfos];
/* static */ int8_t Engine::lfo_value_[kNumLfos];
/* static */ uint8_t Engine::lfo_previous_[kNumLfos];
/* static */ int16_t Engine::mod_[DST_LAST];
/* static */ uint8_t Engine::random_;
/* static */ uint8_t Engine::wheel_;
/* static */ uint8_t Engine::aftertouch_;
/* static */ int8_t Engine::bend_;
/* static */ uint8_t Engine::reverb_wet_;
/* static */ uint8_t Engine::cutoff_;
/* static */ uint8_t Engine::resonance_;
/* static */ uint8_t Engine::vca_;
/* static */ uint8_t Engine::digital_gain_;
/* static */ uint8_t Engine::digital_gain_target_;

// Page-aligned: the reverb addresses its delay lines with 8-bit offsets.
/* static */ uint8_t Reverb::write_ptr_;
/* static */ int8_t Reverb::lp_1_;
/* static */ int8_t Reverb::lp_2_;
/* static */ uint8_t Reverb::rt_;
/* static */ uint8_t Reverb::klp_;
/* static */ uint16_t Reverb::lfo_1_;
/* static */ uint16_t Reverb::lfo_2_;
/* static */ uint8_t Engine::reverb_shed_;
/* static */ uint16_t Reverb::o1_;
/* static */ uint16_t Reverb::o2_;
/* static */ uint16_t DelayFx::delay_;
/* static */ uint16_t DelayFx::phase_;
/* static */ int8_t DelayFx::lp_;

// Mixer inputs, laid out in two pairs so the mixer loop can reach both
// buffers of a pair from one Z pointer (ld Z+ / ldd Z+39).
static uint8_t mix_a[2 * kAudioBlockSize];  // osc 1 | osc 2
static uint8_t mix_b[2 * kAudioBlockSize];  // osc 3 | sub
static uint8_t* const osc_buffer[kNumOsc] = {
  mix_a, mix_a + kAudioBlockSize, mix_b
};
static uint8_t* const sub_buffer = mix_b + kAudioBlockSize;
static uint8_t sync_none[kAudioBlockSize];
static uint8_t sync_out[kAudioBlockSize];    // osc 1 wraps (1 = wrapped)
static int8_t dry[kAudioBlockSize];
// While the oscillators render, two buffers that are only filled later in
// the block (Mix) double as sync buffers: osc 1's wraps as soft sync (2),
// and the unused sync output of osc 2 / 3.
static uint8_t* const sync_soft = reinterpret_cast<uint8_t*>(dry);
static uint8_t* const sync_dummy = mix_b + kAudioBlockSize;
static void ShaperReset(uint8_t fold);
static int8_t reverb_last;
static uint32_t sub_phase;      // 8.16 fractional phase of the sub
static uint32_t sub_increment;
static bool reverb_active;
static uint8_t fx_type = 0xff;  // FxType while active, 0xff: off
static uint8_t reverb_pages_to_clear;  // > 0: tank muted, clearing

/* static */
void Engine::Init() {
  ReadPreset(kNumPresets - 1, reinterpret_cast<uint8_t*>(&patch_));
  note_stack.Init();
  env_amp.Init();
  env_flt.Init();
  env_amp.Trigger(shruthi::DEAD);
  env_flt.Trigger(shruthi::DEAD);
  for (uint8_t i = 0; i < kNumOsc; ++i) {
    osc[i].Reset();
  }
  // Runs once at power-on: everything else starts at zero (.bss). The
  // reverb memory sits outside .bss and is cleared here.
  pitch_value_ = pitch_target_ = 48 << 7;
  velocity_ = 100;
  random_ = 128;
  Reverb::Clear();
  ShaperReset(patch_.fold << 1);
}

/* static */
void Engine::NoteOn(uint8_t note, uint8_t velocity) {
  bool legato = note_stack.size() != 0;
  note_stack.NoteOn(note, velocity);
  pitch_target_ = static_cast<int16_t>(note) << 7;
  velocity_ = velocity;
  random_ = Random::GetByte();
  // Glide always applies when "legato" is off; only on overlapping notes
  // when it is on.
  if (!patch_.glide || (patch_.legato && !legato)) {
    pitch_value_ = pitch_target_;
  }
  if (!legato || !patch_.legato) {
    env_amp.Trigger(shruthi::ATTACK);
    env_flt.Trigger(shruthi::ATTACK);
    pitch_env_value_ = static_cast<int16_t>(patch_.pitch_env) << 6;
  }
  gate_ = 1;
}

/* static */
void Engine::NoteOff(uint8_t note) {
  note_stack.NoteOff(note);
  if (note_stack.size()) {
    // Return to the most recent held note (last-note priority).
    pitch_target_ = static_cast<int16_t>(note_stack.most_recent_note().note) << 7;
    if (!patch_.glide) {
      pitch_value_ = pitch_target_;
    }
  } else {
    env_amp.Trigger(shruthi::RELEASE);
    env_flt.Trigger(shruthi::RELEASE);
    gate_ = 0;
  }
}

/* static */
void Engine::AllNotesOff() {
  note_stack.Clear();
  env_amp.Trigger(shruthi::RELEASE);
  env_flt.Trigger(shruthi::RELEASE);
  gate_ = 0;
}

/* static */
void Engine::LoadPreset(uint8_t index) {
  if (index >= kNumPresets) return;
  ReadPreset(index, reinterpret_cast<uint8_t*>(&patch_));
}

/* static */
void Engine::PitchBend(uint16_t value) {
  // ±bend range (settings, default 2 semitones; 128 units per semitone),
  // and a bipolar modulation source.
  pitch_bend_ = static_cast<int16_t>(
      (static_cast<int32_t>(static_cast<int16_t>(value) - 8192) *
       settings.bend_range) >> 6);
  bend_ = (static_cast<int16_t>(value) - 8192) >> 6;
}

/* static */
void Engine::SetParameter(uint8_t offset, uint8_t value) {
  if (offset < sizeof(Patch)) {
    reinterpret_cast<uint8_t*>(&patch_)[offset] = value;
  }
}

/* static */
uint8_t Engine::GetParameter(uint8_t offset) {
  return offset < sizeof(Patch) ? reinterpret_cast<uint8_t*>(&patch_)[offset] : 0;
}

static inline uint24_t PitchToIncrement(int16_t pitch) {
  while (pitch >= kHighestNote) {
    pitch -= kOctave;
  }
  int16_t ref_pitch = pitch - kPitchTableStart;
  uint8_t num_shifts = 0;
  while (ref_pitch < 0) {
    ref_pitch += kOctave;
    ++num_shifts;
  }
  uint24_t increment;
  uint16_t index = U16ShiftRight4(ref_pitch);
  uint8_t frac = U8ShiftLeft4(ref_pitch);
  uint16_t a = shruthi::ResourcesManager::Lookup<uint16_t, uint16_t>(
      shruthi::lut_res_oscillator_increments, index);
  uint16_t b = shruthi::ResourcesManager::Lookup<uint16_t, uint16_t>(
      shruthi::lut_res_oscillator_increments, index + 1);
  increment.integral = a + U16U8MulShift8(b - a, frac);
  increment.fractional = 0;
  while (num_shifts--) {
    increment = U24ShiftRight(increment);
  }
  return increment;
}

static inline uint8_t Clamp7(int16_t v) {
  return v < 0 ? 0 : (v > 127 ? 127 : v);
}

static inline uint16_t ClipU14(int16_t v) {
  return v < 0 ? 0 : (v > 16383 ? 16383 : v);
}

/* static */
void Engine::UpdateControl() {
  // Glide: exponential approach to the target pitch.
  int16_t delta = pitch_target_ - pitch_value_;
  if (delta) {
    if (!patch_.glide) {
      pitch_value_ = pitch_target_;
    } else {
      uint8_t g = 128 - patch_.glide;  // 1..127
      uint16_t coef = U8U8Mul(g, g) << 2;  // 4..64516
      int16_t step = static_cast<int16_t>(
          (static_cast<int32_t>(delta) * coef) >> 16);
      if (!step) step = delta > 0 ? 1 : -1;
      pitch_value_ += step;
    }
  }

  // Pitch envelope: exponential decay towards 0.
  if (pitch_env_value_) {
    uint8_t coef = 192 + (patch_.pitch_decay >> 1);
    pitch_env_value_ = S16U8MulShift8(pitch_env_value_, coef);
  }

  // LFOs. Rates are modulated by the previous block's matrix output.
  for (uint8_t i = 0; i < kNumLfos; ++i) {
    uint8_t rate = Clamp7(patch_.lfo[i].rate + (mod_[DST_LFO_1_RATE + i] >> 7));
    lfo_phase_[i] += shruthi::ResourcesManager::Lookup<uint16_t, uint8_t>(
        shruthi::lut_res_lfo_increments, rate);
    uint8_t ph = lfo_phase_[i] >> 8;
    int8_t v;
    switch (patch_.lfo[i].shape) {
      case LFO_TRIANGLE:
        {
          uint8_t t = ph << 1;
          if (ph & 0x80) t = ~t;
          v = static_cast<int8_t>(t - 128);
        }
        break;
      case LFO_SINE:
        v = static_cast<int8_t>(pgm_read_byte(shruthi::wav_res_sine + ph) - 128);
        break;
      case LFO_SQUARE:
        v = ph & 0x80 ? -127 : 127;
        break;
      case LFO_SAW_DOWN:
        v = 127 - ph;
        break;
      case LFO_SAW_UP:
        v = static_cast<int8_t>(ph - 128);
        break;
      default:
        v = lfo_value_[i];
        if (ph < lfo_previous_[i]) {
          v = Random::GetByte();
        }
        break;
    }
    lfo_previous_[i] = ph;
    lfo_value_[i] = v;
  }

  // Envelopes.
  env_amp.Update(patch_.amp_attack, patch_.amp_decay, patch_.amp_sustain,
                 patch_.amp_release);
  env_flt.Update(patch_.flt_attack, patch_.flt_decay, patch_.flt_sustain,
                 patch_.flt_release);
  uint8_t amp = env_amp.Render();
  uint8_t flt = env_flt.Render();

  // Modulation sources (bipolar ones stored as int8 in the same byte).
  uint8_t src[SRC_LAST];
  src[SRC_LFO_1] = lfo_value_[0];
  src[SRC_LFO_2] = lfo_value_[1];
  src[SRC_ENV_FILTER] = flt;
  src[SRC_ENV_AMP] = amp;
  src[SRC_VELOCITY] = velocity_ << 1;
  {
    int16_t n = (pitch_value_ - (60 << 7)) >> 6;  // 2 per semitone around C4
    src[SRC_NOTE] = n > 127 ? 127 : (n < -128 ? -128 : n);
  }
  src[SRC_WHEEL] = wheel_ << 1;
  src[SRC_AFTERTOUCH] = aftertouch_ << 1;
  src[SRC_BEND] = bend_;
  src[SRC_RANDOM] = random_;
  src[SRC_NOISE] = Random::GetByte();
  src[SRC_CONSTANT] = 255;

  // Modulation matrix. Each slot adds amount x source to its destination
  // (full amount x full source = +-16k, scaled per destination where it is
  // used). VCA slots multiply instead, Shruthi style: the amount is the
  // depth by which the source scales the VCA (velocity -> VCA is velocity
  // sensitivity, LFO -> VCA is tremolo).
  memset(mod_, 0, sizeof(mod_));
  uint8_t vca_gain = 255;
  // Audio input (mixed into the filter board in analog, after the DAC): a
  // slot routed to "aud" sets how far the analog VCA opens for it; the
  // oscillators then follow the amp envelope digitally.
  uint8_t audio_open = 0;
  bool audio = false;
  for (uint8_t i = 0; i < kNumModSlots; ++i) {
    const ModSlot& m = patch_.mod[i];
    uint8_t d = m.destination;
    if (d == DST_NONE || d >= DST_LAST || !m.amount || m.source >= SRC_LAST) {
      continue;
    }
    uint8_t v = src[m.source];
    bool bipolar = pgm_read_byte(source_bipolar + m.source);
    if (d == DST_VCA || d == DST_AUDIO) {
      uint8_t u = bipolar ? (v ^ 0x80) : v;
      uint8_t depth = m.amount < 0 ? -m.amount : m.amount;
      depth = depth >= 63 ? 255 : depth << 2;
      if (m.amount < 0) u = ~u;
      if (d == DST_AUDIO) {
        uint8_t open = depth == 255 ? u : U8U8MulShift8(depth, u);
        if (open > audio_open) audio_open = open;
        audio = true;
      } else {
        vca_gain = U8U8MulShift8(vca_gain, ~U8U8MulShift8(depth, ~u));
      }
      continue;
    }
    int16_t c = bipolar ? S8S8Mul(m.amount, static_cast<int8_t>(v)) << 1
                        : S8U8Mul(m.amount, v);
    mod_[d] += c;
  }
  uint8_t level = U8U8MulShift8(amp, vca_gain);

  // Filter cutoff (14-bit).
  int16_t cutoff = static_cast<int16_t>(patch_.cutoff) << 7;
  cutoff += S8U8Mul(patch_.filter_env, flt);
  cutoff += static_cast<int16_t>(
      (static_cast<int32_t>(pitch_value_ - (60 << 7)) * patch_.keytrack) >> 7);
  cutoff += mod_[DST_CUTOFF];
  cutoff += 16 << 7;  // Polivoks offset (as in YAM).
  cutoff_ = ClipU14(cutoff) >> 6;

  // Resonance with the Polivoks knee.
  uint8_t res = Clamp7(patch_.resonance + (mod_[DST_RESONANCE] >> 7)) << 1;
  res = (res >> 1) + (res < 128 ? res : 128);
  resonance_ = res >= 252 ? 255 : res;

  // Reverb send (modulatable); the reverb itself is on whenever the patch's
  // mix is above 0, so modulation never flips the VCA mode.
  reverb_wet_ = Clamp7(patch_.reverb_mix + (mod_[DST_REVERB] >> 7)) << 1;

  // VCA: analog when the reverb is off; otherwise the analog VCA stays open
  // and the envelope is applied digitally before the reverb, so tails ring
  // after note-off.
  // With an "aud" slot the analog VCA follows that slot instead, and the
  // envelope is applied digitally (by the reverb path, or to the mixer
  // gains without reverb).
  if (patch_.reverb_mix || audio) {
    vca_ = audio ? audio_open : 255;
    digital_gain_target_ = level;
  } else {
    vca_ = level;
    digital_gain_target_ = 255;
  }
  // Effect type: high nibble of bits. A new type (or switching the effect
  // on) clears the shared memory first.
  uint8_t type = patch_.reverb_mix ? (patch_.bits >> 4) & 3 : 0xff;
  if (type != fx_type) {
    fx_type = type;
    reverb_active = type != 0xff;
    if (reverb_active) {
      reverb_pages_to_clear = kReverbPages;
      reverb_last = 0;
      DelayFx::Reset(type);
    }
  }
}

// Osc 2 slot := osc 1 x osc 2 (ring modulation), both u8 at a[0..39] /
// a[40..79]: ((x - 128) * (y - 128)) >> 8, doubled; the one overflowing
// product (-128 x -128) is clamped. ~18 cycles per sample.
static void RingMod(uint8_t* a) {
#ifdef __AVR__
  uint8_t n = kBlock, x, y;
  asm volatile(
    "1: ld %[x], Z+"          "\n\t"
    "ldd %[y], Z+39"          "\n\t"
    "subi %[x], 0x80"         "\n\t"
    "subi %[y], 0x80"         "\n\t"
    "muls %[x], %[y]"         "\n\t"
    "mov %[y], r1"            "\n\t"
    "cpi %[y], 64"            "\n\t"
    "brne 2f"                 "\n\t"
    "ldi %[y], 63"            "\n\t"
    "2: lsl %[y]"             "\n\t"
    "subi %[y], 0x80"         "\n\t"
    "std Z+39, %[y]"          "\n\t"
    "dec %[n]"                "\n\t"
    "brne 1b"                 "\n\t"
    "clr r1"                  "\n\t"
    : [x] "=&d" (x), [y] "=&d" (y), [n] "+r" (n), [a] "+z" (a)
    :
    : "r0", "memory");
#else
  // Host twin of the asm above (bit-exact).
  for (uint8_t i = 0; i < kBlock; ++i) {
    int8_t x = static_cast<int8_t>(a[i] ^ 0x80);
    int8_t y = static_cast<int8_t>(a[i + kBlock] ^ 0x80);
    int8_t hi = static_cast<int8_t>(static_cast<uint16_t>(x * y) >> 8);
    if (hi == 64) hi = 63;
    a[i + kBlock] = static_cast<uint8_t>(hi << 1) ^ 0x80;
  }
#endif
}

// Osc 2 slot := osc 1 XOR osc 2.
static void XorMod(uint8_t* a) {
  for (uint8_t i = 0; i < kBlock; ++i) {
    a[i + kBlock] ^= a[i];
  }
}

/* static */
void Engine::RenderOscillators() {
  // Pitch modulation: full scale (+-16k) = +-16 semitones.
  int16_t base = pitch_value_ + pitch_bend_ + pitch_env_value_ +
      (mod_[DST_PITCH] >> 3) + settings.tune +
      static_cast<int16_t>(settings.octave) * (12 << 7);
  const uint8_t op = patch_.osc_operator < OP_LAST ? patch_.osc_operator : OP_SUM;
  const uint8_t sync3 = patch_.osc3_sync < SYNC3_LAST ? patch_.osc3_sync : SYNC3_OFF;
  // Osc 1 runs as master / modulator whenever osc 2 or 3 uses it, even at
  // level 0 (the classic silent-master sync sound).
  const bool osc1_needed = op != OP_SUM || sync3 != SYNC3_OFF;
  // Sync needs a YAM-rendered osc 1 (the wavetables report no wraps); osc 2
  // and 3 follow it on every shape except the wavetables.
  bool master_wraps = false;
  uint8_t rendered = 0;
  for (uint8_t i = 0; i < kNumOsc; ++i) {
    const OscPatch& o = patch_.osc[i];
    uint8_t shape = o.shape < kNumShapes ? o.shape : 0;
    if (!shape || !(o.level || (i == 0 && osc1_needed))) {
      // Still advance the sub oscillator pitch from osc 1.
      if (i == 0) {
        uint24_t inc = PitchToIncrement(base);
        sub_increment = ((static_cast<uint32_t>(inc.integral) << 8) | inc.fractional) >> 1;
      }
      continue;
    }
    int16_t pitch = base + (static_cast<int16_t>(o.range) << 7) + (o.detune << 1) +
        (mod_[DST_PITCH_1 + i] >> 3);
    if (pitch < (12 << 7)) pitch = 12 << 7;
    uint24_t increment = PitchToIncrement(pitch);
    if (i == 0) {
      sub_increment = ((static_cast<uint32_t>(increment.integral) << 8) |
                       increment.fractional) >> 1;
    }
    uint8_t param = Clamp7(o.param + ((mod_[DST_PARAM] + mod_[DST_PARAM_1 + i]) >> 7));
    uint8_t note = U15ShiftRight7(pitch);
    rendered |= 1 << i;
    if (shape >= kFirstWavetableShape) {
      RenderWavetable(
          shape - kFirstWavetableShape, param, note,
          increment.fractional, increment.integral & 0xff,
          increment.integral >> 8, &wt_state[i], osc_buffer[i]);
      continue;
    }
    uint8_t* sync_in = sync_none;
    if (master_wraps) {
      uint8_t mode = SYNC3_OFF;
      if (i == 1) {
        mode = (op == OP_HARD_SYNC || op == OP_RING_SYNC) ? SYNC3_HARD :
            (op == OP_SOFT_SYNC ? SYNC3_SOFT : SYNC3_OFF);
      } else {
        mode = sync3;
      }
      if (mode == SYNC3_HARD) sync_in = sync_out;
      if (mode == SYNC3_SOFT) sync_in = sync_soft;
    }
    osc[i].set_parameter(param);
    osc[i].Render(
        pgm_read_byte(shape_map + shape),
        note,
        increment,
        sync_in,
        i == 0 ? sync_out : sync_dummy,
        osc_buffer[i]);
    if (i == 0) {
      master_wraps = true;
      if (op == OP_SOFT_SYNC || sync3 == SYNC3_SOFT) {
        for (uint8_t j = 0; j < kAudioBlockSize; ++j) {
          sync_soft[j] = sync_out[j] << 1;
        }
      }
    }
  }
  // Operators on the osc 2 slot (osc 1 must have played this block).
  if ((rendered & 3) == 3) {
    if (op == OP_RING || op == OP_RING_SYNC) {
      RingMod(mix_a);
    } else if (op == OP_XOR) {
      XorMod(mix_a);
    }
  }
}

// Sub oscillator: square / triangle / 25% pulse, one or two octaves below
// osc 1. 24-bit phase (16.8) kept in three registers; ~10 cycles/sample.
static void RenderSub(uint8_t shape, uint8_t* out) {
  uint32_t inc32 = sub_increment;
  if (shape >= 3) {
    inc32 >>= 1;
    shape -= 3;
  }
  uint8_t il = inc32, im = inc32 >> 8, ih = inc32 >> 16;
  uint8_t pl = sub_phase, pm = sub_phase >> 8, ph = sub_phase >> 16;
#ifdef __AVR__
  uint8_t n = kAudioBlockSize;
  uint8_t v;
  if (shape == 1) {
    asm volatile(
      "1: add %[pl], %[il]"   "\n\t"
      "adc %[pm], %[im]"      "\n\t"
      "adc %[ph], %[ih]"      "\n\t"
      "mov %[v], %[ph]"       "\n\t"
      "lsl %[v]"              "\n\t"
      "sbrc %[ph], 7"         "\n\t"
      "com %[v]"              "\n\t"
      "st X+, %[v]"           "\n\t"
      "dec %[n]"              "\n\t"
      "brne 1b"               "\n\t"
      : [pl] "+r" (pl), [pm] "+r" (pm), [ph] "+r" (ph), [v] "=&r" (v),
        [n] "+r" (n), [out] "+x" (out)
      : [il] "r" (il), [im] "r" (im), [ih] "r" (ih)
      : "memory");
  } else {
    uint8_t threshold = shape == 0 ? 0x80 : 0x40;
    asm volatile(
      "1: add %[pl], %[il]"   "\n\t"
      "adc %[pm], %[im]"      "\n\t"
      "adc %[ph], %[ih]"      "\n\t"
      "cp %[ph], %[th]"       "\n\t"
      "sbc %[v], %[v]"        "\n\t"  // 0xff if ph < threshold
      "com %[v]"              "\n\t"
      "st X+, %[v]"           "\n\t"
      "dec %[n]"              "\n\t"
      "brne 1b"               "\n\t"
      : [pl] "+r" (pl), [pm] "+r" (pm), [ph] "+r" (ph), [v] "=&r" (v),
        [n] "+r" (n), [out] "+x" (out)
      : [il] "r" (il), [im] "r" (im), [ih] "r" (ih), [th] "r" (threshold)
      : "memory");
  }
#else
  // Host twin of the asm above (bit-exact).
  for (uint8_t i = 0; i < kAudioBlockSize; ++i) {
    uint32_t p = (static_cast<uint32_t>(ph) << 16) | (static_cast<uint32_t>(pm) << 8) | pl;
    p = (p + ((static_cast<uint32_t>(ih) << 16) | (static_cast<uint32_t>(im) << 8) | il)) & 0xffffff;
    pl = p; pm = p >> 8; ph = p >> 16;
    uint8_t v;
    if (shape == 1) {
      v = ph << 1;
      if (ph & 0x80) v = ~v;
    } else {
      v = ph < (shape == 0 ? 0x80 : 0x40) ? 0 : 255;
    }
    *out++ = v;
  }
#endif
  sub_phase = static_cast<uint32_t>(pl) | (static_cast<uint32_t>(pm) << 8) |
              (static_cast<uint32_t>(ph) << 16);
}

// Waveshaper: fold -> drive -> soft clip, baked into a 256-entry RAM table
// indexed by the saturated mixer output (x ^ 0x80) and holding the final
// unsigned output sample. Fold and drive therefore cost nothing per sample.
// When their settings change, the spare table is rebuilt 16 entries per block
// (16 blocks, ~16 ms) and then swapped in.
// Two 256-byte pages at a fixed, page-aligned address (bass_shaper,
// declared in audio_io.h).
#define shaper bass_shaper
static uint8_t shaper_active;

static inline int8_t SoftClip(int8_t x) {
  return pgm_read_byte(soft_clip + static_cast<uint8_t>(x ^ 0x80));
}

static inline int8_t Clip8(int16_t v) {
  return v > 127 ? 127 : (v < -128 ? -128 : static_cast<int8_t>(v));
}

// Shaper settings baked into one table.
struct ShaperKey {
  uint8_t fold;
  uint8_t drive_gain;   // 16 = 1x
  uint8_t shape;        // DirtShape
  uint8_t gain;         // level into the filter, 64 = unity
  uint8_t bits;         // bits removed
};

static uint8_t ShapeSample(uint8_t index, const ShaperKey& k) {
  int8_t x = static_cast<int8_t>(index ^ 0x80);
  if (k.fold) {
    // Triangle folder: one fold period maps onto the 16-bit wrap.
    uint16_t fold_gain = 128 + (static_cast<uint16_t>(k.fold) << 2);
    uint16_t w = static_cast<uint16_t>(
        static_cast<int16_t>(x) * fold_gain) + 0x4000;
    if (w & 0x8000) w = ~w;
    x = static_cast<uint8_t>(static_cast<uint16_t>(w << 1) >> 8) - 128;
  }
  // Drive: y / 16 is the driven sample.
  int16_t y = S8U8Mul(x, k.drive_gain);
  int8_t c = y >= 2032 ? 127 : (y < -2032 ? -128 : static_cast<int8_t>(y >> 4));
  int8_t out;
  switch (k.shape) {
    case DIRT_HARD:
      out = c;
      break;
    case DIRT_TUBE:
      // Negative half clips earlier: even harmonics, like a single-ended
      // tube stage.
      out = c >= 0 ? SoftClip(c) :
          static_cast<int8_t>(S8U8MulShift8(SoftClip(Clip8((c * 3) >> 1)), 171));
      break;
    case DIRT_RECTIFY:
      {
        uint8_t m = c < 0 ? -c : c;   // 0..128
        out = Clip8((static_cast<int16_t>(m) << 1) - 128);
      }
      break;
    case DIRT_SINE:
      // sin(pi/2 * driven / 128); the drive folds it round the circle.
      // wav_res_sine is 0.5 - 0.5 cos, so sin(k) = 1 - 2 v[k - 64].
      out = static_cast<int8_t>(
          128 - pgm_read_byte(shruthi::wav_res_sine +
                              static_cast<uint8_t>((y >> 5) + 192)));
      break;
    case DIRT_FUZZ:
      out = Clip8(static_cast<int16_t>(c) * 12);
      break;
    default:
      out = SoftClip(c);
      break;
  }
  if (k.gain != 64) {
    out = Clip8((static_cast<int16_t>(out) * k.gain) >> 6);
  }
  uint8_t u = static_cast<uint8_t>(out) ^ 0x80;
  if (k.bits) {
    u &= static_cast<uint8_t>(0xff << k.bits);
  }
  return u;
}

static ShaperKey shaper_key[2];
static uint8_t shaper_build_pos;  // next entry to build (wraps to 0 when done)
static bool shaper_building;

static void ShaperBuild(uint8_t table, uint8_t from, uint8_t count) {
  uint8_t* t = shaper[table] + from;
  const ShaperKey& k = shaper_key[table];
  do {
    *t++ = ShapeSample(from++, k);
  } while (--count);
}

static void ShaperUpdate(const ShaperKey& key, bool immediate) {
  uint8_t a = shaper_active;
  if (immediate) {
    shaper_key[a] = key;
    ShaperBuild(a, 0, 0);  // count 0 = 256
    shaper_building = false;
    return;
  }
  uint8_t b = a ^ 1;
  if (!shaper_building) {
    if (!memcmp(&key, &shaper_key[a], sizeof(ShaperKey))) {
      return;
    }
    shaper_building = true;
    shaper_build_pos = 0;
    shaper_key[b] = key;
  }
  ShaperBuild(b, shaper_build_pos, 16);
  shaper_build_pos += 16;
  if (shaper_build_pos == 0) {  // wrapped: all 256 entries done
    shaper_active = b;
    shaper_building = false;
  }
}

static void ShaperReset(uint8_t fold) {
  shaper_active = 0;
  ShaperKey k = { fold, 16, DIRT_CUBIC, 64, 0 };
  ShaperUpdate(k, true);
}

// Mixer: sums 4 sources (u8 samples; s8 contributions = (x - 128) * g / 256)
// plus optional noise, saturates to s8, and maps through the shaper table to
// the final unsigned sample. Inactive sources have gain 0, so their buffer
// content is irrelevant. ~50 cycles per sample (+8 with noise).
static __attribute__((noinline)) void MixFour(
    const uint8_t* a, const uint8_t* b, uint8_t* out, const uint8_t* table,
    uint8_t g0, uint8_t g1, uint8_t g2, uint8_t g3,
    uint8_t noise_gain, uint8_t* noise_state) {
#ifdef __AVR__
  uint8_t n = kAudioBlockSize;
  uint8_t t, u, lo, hi;
  uint8_t nz = *noise_state;
  uint8_t page = static_cast<uint8_t>(reinterpret_cast<uint16_t>(table) >> 8);
  asm volatile(
    "1:"                    "\n\t"
    "movw r30, %[a]"        "\n\t"
    "ld %[t], Z+"           "\n\t"
    "ldd %[u], Z+39"        "\n\t"
    "movw %[a], r30"        "\n\t"
    "subi %[t], 0x80"       "\n\t"
    "mulsu %[t], %[g0]"     "\n\t"
    "mov %[lo], r1"         "\n\t"
    "clr %[hi]"             "\n\t"
    "sbrc r1, 7"            "\n\t"
    "com %[hi]"             "\n\t"
    "subi %[u], 0x80"       "\n\t"
    "mulsu %[u], %[g1]"     "\n\t"
    "clr %[t]"              "\n\t"  // t = 0 (r1 holds the product)
    "add %[lo], r1"         "\n\t"
    "adc %[hi], %[t]"       "\n\t"
    "sbrc r1, 7"            "\n\t"
    "dec %[hi]"             "\n\t"
    "movw r30, %[b]"        "\n\t"
    "ld %[t], Z+"           "\n\t"
    "ldd %[u], Z+39"        "\n\t"
    "movw %[b], r30"        "\n\t"
    "subi %[t], 0x80"       "\n\t"
    "mulsu %[t], %[g2]"     "\n\t"
    "clr %[t]"              "\n\t"  // clr before add: it clears carry
    "add %[lo], r1"         "\n\t"
    "adc %[hi], %[t]"       "\n\t"
    "sbrc r1, 7"            "\n\t"
    "dec %[hi]"             "\n\t"
    "subi %[u], 0x80"       "\n\t"
    "mulsu %[u], %[g3]"     "\n\t"
    "add %[lo], r1"         "\n\t"
    "adc %[hi], %[t]"       "\n\t"
    "sbrc r1, 7"            "\n\t"
    "dec %[hi]"             "\n\t"
    // Noise: nz = nz * 73 + 1, contribution nz * gain / 256 (signed).
    "tst %[ng]"             "\n\t"
    "breq 4f"               "\n\t"
    "ldi %[u], 73"          "\n\t"
    "mul %[nz], %[u]"       "\n\t"
    "mov %[u], r0"          "\n\t"
    "inc %[u]"              "\n\t"
    "mov %[nz], %[u]"       "\n\t"
    "mulsu %[u], %[ng]"     "\n\t"
    "add %[lo], r1"         "\n\t"
    "adc %[hi], %[t]"       "\n\t"
    "sbrc r1, 7"            "\n\t"
    "dec %[hi]"             "\n\t"
    "4:"                    "\n\t"
    // Saturate hi:lo to s8.
    "mov %[t], %[lo]"       "\n\t"
    "lsl %[t]"              "\n\t"
    "sbc %[t], %[t]"        "\n\t"
    "cp %[t], %[hi]"        "\n\t"
    "breq 2f"               "\n\t"
    "ldi %[lo], 0x7f"       "\n\t"
    "sbrc %[hi], 7"         "\n\t"
    "ldi %[lo], 0x80"       "\n\t"
    "2:"                    "\n\t"
    // Shaper table (page aligned): index = x ^ 0x80.
    "subi %[lo], 0x80"      "\n\t"
    "mov r30, %[lo]"        "\n\t"
    "mov r31, %[page]"      "\n\t"
    "ld %[lo], Z"           "\n\t"
    "st X+, %[lo]"          "\n\t"
    "dec %[n]"              "\n\t"
    "brne 1b"               "\n\t"
    "clr r1"                "\n\t"
    : [a] "+r" (a), [b] "+r" (b), [out] "+x" (out), [n] "+r" (n),
      [t] "=&a" (t), [u] "=&a" (u), [lo] "=&d" (lo), [hi] "=&r" (hi),
      [nz] "+r" (nz)
    : [g0] "a" (g0), [g1] "a" (g1), [g2] "a" (g2), [g3] "a" (g3),
      [ng] "a" (noise_gain), [page] "r" (page)
    : "r0", "r30", "r31", "memory"
  );
#else
  // Host twin of the asm above (bit-exact).
  uint8_t nz = *noise_state;
  for (uint8_t i = 0; i < kAudioBlockSize; ++i) {
    int16_t acc = static_cast<int16_t>(static_cast<int8_t>(a[i] ^ 0x80) * g0) >> 8;
    acc += static_cast<int16_t>(static_cast<int8_t>(a[i + 40] ^ 0x80) * g1) >> 8;
    acc += static_cast<int16_t>(static_cast<int8_t>(b[i] ^ 0x80) * g2) >> 8;
    acc += static_cast<int16_t>(static_cast<int8_t>(b[i + 40] ^ 0x80) * g3) >> 8;
    if (noise_gain) {
      nz = static_cast<uint8_t>(nz * 73 + 1);
      acc += static_cast<int16_t>(static_cast<int8_t>(nz) * noise_gain) >> 8;
    }
    int8_t x = acc > 127 ? 127 : (acc < -128 ? -128 : acc);
    out[i] = table[static_cast<uint8_t>(x) ^ 0x80];
  }
#endif
  *noise_state = nz;
}

// a + b, saturated to s8, as an unsigned output sample.
static inline __attribute__((always_inline)) uint8_t SatAddOut(int8_t a, int8_t b) {
#ifdef __AVR__
  asm(
    "add %[a], %[b]"           "\n\t"
    "brvc 1f"                  "\n\t"
    "ldi %[a], 0x7f"           "\n\t"
    "sbrc %[b], 7"             "\n\t"
    "ldi %[a], 0x80"           "\n\t"
    "1: subi %[a], 0x80"       "\n\t"
    : [a] "+d" (a)
    : [b] "r" (b));
  return static_cast<uint8_t>(a);
#else
  int16_t v = a + b;
  v = v > 127 ? 127 : (v < -128 ? -128 : v);
  return static_cast<uint8_t>(v) ^ 0x80;
#endif
}

static uint8_t noise_state = 1;

// Reverb path, 10 samples (one tank tick): digital VCA in place (d holds shaper output as
// unsigned samples on entry, signed VCA'd samples on exit); returns their
// average for the reverb input. ~11 cycles/sample.
static inline __attribute__((always_inline)) int8_t VcaGroup(uint8_t* d, uint8_t g) {
#ifdef __AVR__
  // zero/sl/sh are cleared inside the asm: given as inputs holding 0, gcc
  // put zero and sl in the same register, so "adc sh, zero" added the
  // running sum (found by host/test/twin_engine.cc).
  uint8_t n = kReverbGroup, t, zero, sl, sh;
  asm volatile(
    "clr %[z]"              "\n\t"
    "clr %[sl]"             "\n\t"
    "clr %[sh]"             "\n\t"
    "1: ld %[t], X"         "\n\t"
    "subi %[t], 0x80"       "\n\t"
    "mulsu %[t], %[g]"      "\n\t"
    "st X+, r1"             "\n\t"
    "add %[sl], r1"         "\n\t"
    "adc %[sh], %[z]"       "\n\t"
    "sbrc r1, 7"            "\n\t"
    "dec %[sh]"             "\n\t"
    "dec %[n]"              "\n\t"
    "brne 1b"               "\n\t"
    "clr r1"                "\n\t"
    : [d] "+x" (d), [n] "+r" (n), [t] "=&a" (t), [sl] "=&r" (sl), [sh] "=&r" (sh),
      [z] "=&r" (zero)
    : [g] "a" (g)
    : "r0", "memory");
#else
  uint8_t sl, sh;
  {
    int16_t acc = 0;
    for (uint8_t j = 0; j < kReverbGroup; ++j) {
      int8_t y = static_cast<int16_t>(static_cast<int8_t>(d[j] ^ 0x80) * g) >> 8;
      d[j] = static_cast<uint8_t>(y);
      acc += y;
    }
    sl = acc; sh = static_cast<uint16_t>(acc) >> 8;
  }
#endif
  int16_t sum = static_cast<int16_t>((static_cast<uint16_t>(sh) << 8) | sl);
  return static_cast<int8_t>((sum * 25) >> 8);  // / 10.24 (|sum| <= 1280)
}

// Reverb path, 10 samples: out = saturate(y + wet) as unsigned samples, with
// wet a linear ramp in 8.8 fixed point. ~12 cycles/sample.
static inline __attribute__((always_inline)) void WetGroup(
    const int8_t* y, uint8_t* out, int16_t wet, int16_t step) {
#ifdef __AVR__
  uint8_t n = kReverbGroup, t;
  asm volatile(
    "1: add %A[w], %A[s]"   "\n\t"
    "adc %B[w], %B[s]"      "\n\t"
    "ld %[t], X+"           "\n\t"
    "add %[t], %B[w]"       "\n\t"
    "brvc 2f"               "\n\t"
    "ldi %[t], 0x7f"        "\n\t"
    "sbrc %B[w], 7"         "\n\t"
    "ldi %[t], 0x80"        "\n\t"
    "2: subi %[t], 0x80"    "\n\t"
    "st Z+, %[t]"           "\n\t"
    "dec %[n]"              "\n\t"
    "brne 1b"               "\n\t"
    : [y] "+x" (y), [o] "+z" (out), [w] "+r" (wet), [n] "+r" (n), [t] "=&d" (t)
    : [s] "r" (step)
    : "memory");
#else
  for (uint8_t j = 0; j < kReverbGroup; ++j) {
    wet += step;
    *out++ = SatAddOut(y[j], static_cast<int8_t>(static_cast<uint16_t>(wet) >> 8));
  }
#endif
}

// Sample-rate reduction: each sample is held for n + 1 samples (n = 0 off),
// counted across blocks.
static uint8_t decimate_count;
static uint8_t decimate_hold;
static void Decimate(uint8_t* out, uint8_t n) {
  if (!n) return;
  if (n > 15) n = 15;
  uint8_t count = decimate_count, hold = decimate_hold;
  for (uint8_t i = 0; i < kAudioBlockSize; ++i) {
    if (!count) {
      hold = out[i];
      count = n;
    } else {
      --count;
    }
    out[i] = hold;
  }
  decimate_count = count;
  decimate_hold = hold;
}

/* static */
void Engine::Mix() {
  // Gains are level (0..127): each source contributes at most half scale, so
  // the mixer reaches full scale with two sources at full level and
  // saturates (softly, through the shaper) beyond.
  uint8_t g0 = patch_.osc[0].shape ?
      Clamp7(patch_.osc[0].level + (mod_[DST_LEVEL_1] >> 7)) : 0;
  uint8_t g1 = patch_.osc[1].shape ?
      Clamp7(patch_.osc[1].level + (mod_[DST_LEVEL_2] >> 7)) : 0;
  uint8_t g2 = patch_.osc[2].shape ?
      Clamp7(patch_.osc[2].level + (mod_[DST_LEVEL_3] >> 7)) : 0;
  uint8_t g3 = Clamp7(patch_.sub_level + (mod_[DST_SUB] >> 7));
  uint8_t noise_level = Clamp7(patch_.noise_level + (mod_[DST_NOISE] >> 7));
  if (!reverb_active && digital_gain_target_ != 255) {
    // Digital VCA without reverb (audio-input patches): envelope x gains.
    uint8_t dg = digital_gain_target_;
    g0 = U8U8MulShift8(g0, dg);
    g1 = U8U8MulShift8(g1, dg);
    g2 = U8U8MulShift8(g2, dg);
    g3 = U8U8MulShift8(g3, dg);
    noise_level = U8U8MulShift8(noise_level, dg);
  }
  if (g3) {
    RenderSub(patch_.sub_shape, sub_buffer);
  }

  uint8_t fold = Clamp7(patch_.fold + (mod_[DST_FOLD] >> 7)) << 1;
  uint8_t drive = Clamp7(patch_.drive + (mod_[DST_DRIVE] >> 7)) << 1;
  ShaperKey key;
  key.fold = fold;
  key.drive_gain = 16 + U8U8MulShift8(U8U8MulShift8(drive, drive), 239);
  key.shape = patch_.dirt_shape < DIRT_LAST ? patch_.dirt_shape : DIRT_CUBIC;
  key.gain = patch_.filter_gain;
  key.bits = patch_.bits & 7;
  ShaperUpdate(key, false);
  const uint8_t* page = shaper[shaper_active];

  uint8_t* out = audio_block();
  uint8_t* const block = out;
  if (!reverb_active) {
    MixFour(mix_a, mix_b, out, page, g0, g1, g2, g3,
            noise_level, &noise_state);
    Decimate(block, patch_.decimate);
    audio_commit_block();
    digital_gain_ = digital_gain_target_;
    return;
  }

  uint8_t* d = reinterpret_cast<uint8_t*>(dry);
  MixFour(mix_a, mix_b, d, page, g0, g1, g2, g3,
          noise_level, &noise_state);

  // Reverb mode. Per group of 10 samples (the tank runs at 3.92 kHz):
  // digital VCA gain stepped per group, one reverb tick on the group
  // average, then dry + linearly interpolated wet. The wet signal is scaled
  // once per tick. Decay 0..127 -> loop gain 160..244; damping 0..127 ->
  // loop lowpass coefficient 255 (open) .. 17.
  const uint8_t p1 = patch_.reverb_decay, p2 = patch_.reverb_damp;
  const uint8_t type = fx_type;
  Reverb::set_params(160 + ((p1 * 85) >> 7), 255 - ((p2 * 15) >> 3));
  uint8_t wet_gain = reverb_wet_;
  uint8_t shed = reverb_shed_;
  if (reverb_pages_to_clear) {
    // Fresh tank: clear one page per block; the tank stays silent until
    // it is clean.
    Reverb::ClearPage(--reverb_pages_to_clear);
    shed = 1;
  }
  // Digital VCA gain in 8.8 fixed point, 4 steps per block of
  // delta * 256 / 4: the last one lands exactly on the target.
  uint16_t dg = static_cast<uint16_t>(digital_gain_) << 8;
  int16_t dg_inc = (static_cast<int16_t>(digital_gain_target_) -
                    static_cast<int16_t>(digital_gain_)) * 64;
  if (type == FX_CHORUS || type == FX_FLANGER) {
    // Full-rate modulated delay; when shedding, dry only.
    for (uint8_t k = 0; k < kReverbTicks; ++k) {
      dg += dg_inc;
      VcaGroup(d + k * kReverbGroup, dg >> 8);
    }
    const int8_t* y = reinterpret_cast<const int8_t*>(dry);
    if (shed) {
      for (uint8_t i = 0; i < kAudioBlockSize; ++i) out[i] = y[i] ^ 0x80;
    } else {
      DelayFx::Mod(y, out, DelayFx::ModBlock(type, p1, p2), wet_gain);
    }
    digital_gain_ = digital_gain_target_;
    Decimate(block, patch_.decimate);
    audio_commit_block();
    return;
  }
  if (!shed) {
    if (type == FX_ECHO) {
      DelayFx::EchoBlock(p1, p2);
    } else {
      Reverb::UpdateLfos();
    }
  }
  int8_t wet = reverb_last;
  for (uint8_t k = 0; k < kReverbTicks; ++k) {
    dg += dg_inc;
    int8_t avg = VcaGroup(d, dg >> 8);
    int8_t w = shed ? wet : S8U8MulShift8(
        type == FX_ECHO ? DelayFx::EchoTick(avg) : Reverb::Tick(avg),
        wet_gain);
    // Wet in 8.8 fixed point: 10 steps of (w - wet) * 25.5 end within one
    // LSB of w (25.6 could overflow 16 bits); the next group starts on w.
    int16_t delta = static_cast<int16_t>(w) - wet;
    WetGroup(reinterpret_cast<const int8_t*>(d), out,
             static_cast<int16_t>(wet) << 8,
             static_cast<int16_t>(delta * 25 + (delta >> 1)));
    wet = w;
    d += kReverbGroup;
    out += kReverbGroup;
  }
  reverb_last = wet;
  digital_gain_ = digital_gain_target_;
  Decimate(block, patch_.decimate);
  audio_commit_block();
}

/* static */
void Engine::ProcessBlock() {
  UpdateControl();
  RenderOscillators();
  Mix();
}

}  // namespace bass
