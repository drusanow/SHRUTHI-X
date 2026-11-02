// Shruthi BASS firmware: mono voice engine.

#include "bass/engine.h"

#include <string.h>

#include "avrlib/op.h"
#include "avrlib/random.h"
#include "avrlib/resources_manager.h"
#include "bass/reverb.h"
#include "bass/wavetable_osc.h"
#include "bass/audio_io.h"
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

// Cubic soft-clip curve 1.5u - 0.5u^3, u in [-1, 1), as signed samples.
// Page-aligned so the mixer asm can index it with Z = (hi8(table), x^0x80).
static const prog_int8_t soft_clip[256] PROGMEM __attribute__((aligned(256))) = {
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

static const prog_char init_patch[] PROGMEM = {
  // osc: shape, param, range, detune, level
  1, 0, 0, 0, 100,
  2, 64, -12, 3, 70,
  0, 0, 0, 0, 0,
  60, 0, 0,          // sub level, sub shape, noise
  0, 0,              // drive, fold
  40, 20, 30, 64, FILTER_LP,
  0, 50, 100, 20,    // amp ADSR
  0, 45, 20, 30,     // filter ADSR
  0, 60,             // pitch env, decay
  0, 1,              // glide, legato
  60, LFO_TRIANGLE, 0, 0, 0,
  20, 0, 40,         // velocity -> cutoff, drive, amp
  0, 80, 90,         // reverb mix, decay, damp
  'i', 'n', 'i', 't', ' ', ' ', ' ', ' ',
};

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
/* static */ uint16_t Engine::lfo_phase_;
/* static */ int8_t Engine::lfo_value_;
/* static */ uint8_t Engine::lfo_sh_;
/* static */ uint8_t Engine::cutoff_;
/* static */ uint8_t Engine::resonance_;
/* static */ uint8_t Engine::vca_;
/* static */ uint8_t Engine::digital_gain_;
/* static */ uint8_t Engine::digital_gain_target_;

// Page-aligned: the reverb addresses its delay lines with 8-bit offsets.
/* static */ int8_t Reverb::mem_[kReverbSize] __attribute__((aligned(256)));
/* static */ uint8_t Reverb::write_ptr_;
/* static */ int8_t Reverb::lp_l_;
/* static */ int8_t Reverb::lp_r_;
/* static */ uint8_t Reverb::decay_;
/* static */ uint8_t Reverb::damp_;

// Mixer inputs, laid out in two pairs so the mixer loop can reach both
// buffers of a pair from one Z pointer (ld Z+ / ldd Z+39).
static uint8_t mix_a[2 * kAudioBlockSize];  // osc 1 | osc 2
static uint8_t mix_b[2 * kAudioBlockSize];  // osc 3 | sub
static uint8_t* const osc_buffer[kNumOsc] = {
  mix_a, mix_a + kAudioBlockSize, mix_b
};
static uint8_t* const sub_buffer = mix_b + kAudioBlockSize;
static uint8_t sync_none[kAudioBlockSize];
static uint8_t sync_out[kAudioBlockSize];
static int8_t dry[kAudioBlockSize];
static void ShaperReset(uint8_t fold);
static int8_t reverb_last;
static uint32_t sub_phase;      // 8.16 fractional phase of the sub
static uint32_t sub_increment;
static bool reverb_active;

/* static */
void Engine::Init() {
  memcpy_P(&patch_, init_patch, sizeof(Patch));
  note_stack.Init();
  env_amp.Init();
  env_flt.Init();
  env_amp.Trigger(shruthi::DEAD);
  env_flt.Trigger(shruthi::DEAD);
  for (uint8_t i = 0; i < kNumOsc; ++i) {
    osc[i].Reset();
  }
  memset(sync_none, 0, sizeof(sync_none));
  pitch_value_ = pitch_target_ = 48 << 7;
  pitch_bend_ = 0;
  pitch_env_value_ = 0;
  velocity_ = 100;
  gate_ = 0;
  lfo_phase_ = 0;
  digital_gain_ = digital_gain_target_ = 0;
  reverb_active = false;
  Reverb::Clear();
  ShaperReset(patch_.fold << 1);
}

/* static */
void Engine::NoteOn(uint8_t note, uint8_t velocity) {
  bool legato = note_stack.size() != 0;
  note_stack.NoteOn(note, velocity);
  pitch_target_ = static_cast<int16_t>(note) << 7;
  velocity_ = velocity;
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
void Engine::PitchBend(uint16_t value) {
  // ±2 semitones.
  pitch_bend_ = (static_cast<int16_t>(value) - 8192) >> 5;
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

  // LFO.
  lfo_phase_ += shruthi::ResourcesManager::Lookup<uint16_t, uint8_t>(
      shruthi::lut_res_lfo_increments, patch_.lfo_rate);
  uint8_t ph = lfo_phase_ >> 8;
  switch (patch_.lfo_shape) {
    case LFO_TRIANGLE:
      {
        uint8_t t = ph << 1;
        if (ph & 0x80) t = ~t;
        lfo_value_ = static_cast<int8_t>(t - 128);
      }
      break;
    case LFO_SAW_DOWN:
      lfo_value_ = 127 - ph;
      break;
    case LFO_SQUARE:
      lfo_value_ = ph & 0x80 ? -127 : 127;
      break;
    default:
      if (ph < lfo_sh_) {
        lfo_value_ = Random::GetByte();
      }
      lfo_sh_ = ph;
      break;
  }

  // Envelopes.
  env_amp.Update(patch_.amp_attack, patch_.amp_decay, patch_.amp_sustain,
                 patch_.amp_release);
  env_flt.Update(patch_.flt_attack, patch_.flt_decay, patch_.flt_sustain,
                 patch_.flt_release);
  uint8_t amp = env_amp.Render();
  uint8_t flt = env_flt.Render();

  // Velocity scaling of the amplitude: vel_amp = 0 ignores velocity.
  uint8_t vel_loss = U8U8MulShift8(patch_.vel_amp << 1, (127 - velocity_) << 1);
  uint8_t level = U8U8MulShift8(amp, ~vel_loss);

  // Filter cutoff (14-bit).
  int16_t cutoff = static_cast<int16_t>(patch_.cutoff) << 7;
  cutoff += S8U8Mul(patch_.filter_env, flt);
  cutoff += static_cast<int16_t>(
      (static_cast<int32_t>(pitch_value_ - (60 << 7)) * patch_.keytrack) >> 7);
  cutoff += S8S8Mul(patch_.lfo_cutoff, lfo_value_) >> 1;
  cutoff += U8U8Mul(patch_.vel_cutoff, velocity_) >> 1;
  cutoff += 16 << 7;  // Polivoks offset (as in YAM).
  cutoff_ = ClipU14(cutoff) >> 6;

  // Resonance with the Polivoks knee.
  uint8_t res = patch_.resonance << 1;
  res = (res >> 1) + (res < 128 ? res : 128);
  resonance_ = res >= 252 ? 255 : res;

  // VCA: analog when the reverb is off; otherwise the analog VCA stays open
  // and the envelope is applied digitally before the reverb, so tails ring
  // after note-off.
  if (patch_.reverb_mix) {
    vca_ = 255;
    digital_gain_target_ = level;
    if (!reverb_active) {
      Reverb::Clear();
      reverb_active = true;
    }
  } else {
    vca_ = level;
    digital_gain_target_ = 255;
    reverb_active = false;
  }
}

/* static */
void Engine::RenderOscillators() {
  int16_t base = pitch_value_ + pitch_bend_ + pitch_env_value_;
  base += S8S8Mul(patch_.lfo_pitch, lfo_value_) >> 6;
  for (uint8_t i = 0; i < kNumOsc; ++i) {
    const OscPatch& o = patch_.osc[i];
    uint8_t shape = o.shape < kNumShapes ? o.shape : 0;
    if (!shape || !o.level) {
      // Still advance the sub oscillator pitch from osc 1.
      if (i == 0) {
        uint24_t inc = PitchToIncrement(base);
        sub_increment = ((static_cast<uint32_t>(inc.integral) << 8) | inc.fractional) >> 1;
      }
      continue;
    }
    int16_t pitch = base + (static_cast<int16_t>(o.range) << 7) + (o.detune << 1);
    if (pitch < (12 << 7)) pitch = 12 << 7;
    uint24_t increment = PitchToIncrement(pitch);
    if (i == 0) {
      sub_increment = ((static_cast<uint32_t>(increment.integral) << 8) |
                       increment.fractional) >> 1;
    }
    uint8_t param = Clamp7(o.param + (S8S8Mul(patch_.lfo_param, lfo_value_) >> 7));
    uint8_t note = U15ShiftRight7(pitch);
    if (shape >= kFirstWavetableShape) {
      RenderWavetable(
          shape - kFirstWavetableShape, param, note,
          increment.fractional, increment.integral & 0xff,
          increment.integral >> 8, &wt_state[i], osc_buffer[i]);
      continue;
    }
    osc[i].set_parameter(param);
    osc[i].Render(
        pgm_read_byte(shape_map + shape),
        note,
        increment,
        sync_none,
        sync_out,
        osc_buffer[i]);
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
  sub_phase = static_cast<uint32_t>(pl) | (static_cast<uint32_t>(pm) << 8) |
              (static_cast<uint32_t>(ph) << 16);
}

// Waveshaper: fold -> drive -> soft clip, baked into a 256-entry RAM table
// indexed by the saturated mixer output (x ^ 0x80) and holding the final
// unsigned output sample. Fold and drive therefore cost nothing per sample.
// When their settings change, the spare table is rebuilt 32 entries per block
// (8 blocks) and then swapped in.
static uint8_t shaper[2][256] __attribute__((aligned(256)));
static uint8_t shaper_active;
static uint8_t shaper_fold[2];
static uint8_t shaper_drive[2];
static uint8_t shaper_build_pos;  // next entry to build (wraps to 0 when done)
static bool shaper_building;

static inline int8_t SoftClip(int8_t x) {
  return pgm_read_byte(soft_clip + static_cast<uint8_t>(x ^ 0x80));
}

static uint8_t ShapeSample(uint8_t index, uint8_t fold, uint8_t drive_gain) {
  int8_t x = static_cast<int8_t>(index ^ 0x80);
  if (fold) {
    // Triangle folder: one fold period maps onto the 16-bit wrap.
    uint16_t fold_gain = 128 + (static_cast<uint16_t>(fold) << 2);
    uint16_t w = static_cast<uint16_t>(
        static_cast<int16_t>(x) * fold_gain) + 0x4000;
    if (w & 0x8000) w = ~w;
    x = static_cast<uint8_t>(static_cast<uint16_t>(w << 1) >> 8) - 128;
  }
  if (drive_gain != 16) {
    int16_t y = S8U8Mul(x, drive_gain);  // soft clip input is y / 16
    x = y >= 2032 ? 127 : (y < -2032 ? -128 : static_cast<int8_t>(y >> 4));
  }
  return static_cast<uint8_t>(SoftClip(x)) ^ 0x80;
}

static void ShaperBuild(uint8_t table, uint8_t fold, uint8_t drive_gain,
                        uint8_t from, uint8_t count) {
  uint8_t* t = shaper[table] + from;
  do {
    *t++ = ShapeSample(from++, fold, drive_gain);
  } while (--count);
}

static void ShaperUpdate(uint8_t fold, uint8_t drive_gain, bool immediate) {
  uint8_t a = shaper_active;
  if (immediate) {
    ShaperBuild(a, fold, drive_gain, 0, 0);  // count 0 = 256
    shaper_fold[a] = fold;
    shaper_drive[a] = drive_gain;
    shaper_building = false;
    return;
  }
  uint8_t b = a ^ 1;
  if (!shaper_building) {
    if (fold == shaper_fold[a] && drive_gain == shaper_drive[a]) {
      return;
    }
    shaper_building = true;
    shaper_build_pos = 0;
    shaper_fold[b] = fold;
    shaper_drive[b] = drive_gain;
  }
  ShaperBuild(b, shaper_fold[b], shaper_drive[b], shaper_build_pos, 32);
  shaper_build_pos += 32;
  if (shaper_build_pos == 0) {  // wrapped: all 256 entries done
    shaper_active = b;
    shaper_building = false;
  }
}

static void ShaperReset(uint8_t fold) {
  shaper_active = 0;
  ShaperUpdate(fold, 16, true);
}

// Mixer: sums 4 sources (u8 samples; s8 contributions = (x - 128) * g / 256)
// plus optional noise, saturates to s8, and maps through the shaper table to
// the final unsigned sample. Inactive sources have gain 0, so their buffer
// content is irrelevant. ~50 cycles per sample (+8 with noise).
static inline __attribute__((always_inline)) void MixFour(
    const uint8_t* a, const uint8_t* b, uint8_t* out, uint8_t page,
    uint8_t g0, uint8_t g1, uint8_t g2, uint8_t g3,
    uint8_t noise_gain, uint8_t* noise_state) {
  uint8_t n = kAudioBlockSize;
  uint8_t t, u, lo, hi;
  uint8_t nz = *noise_state;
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
  *noise_state = nz;
}

// a + b, saturated to s8, as an unsigned output sample.
static inline __attribute__((always_inline)) uint8_t SatAddOut(int8_t a, int8_t b) {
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
}

static uint8_t noise_state = 1;

/* static */
void Engine::Mix() {
  // Gains are level (0..127): each source contributes at most half scale, so
  // the mixer reaches full scale with two sources at full level and
  // saturates (softly, through the shaper) beyond.
  uint8_t g0 = patch_.osc[0].shape ? patch_.osc[0].level : 0;
  uint8_t g1 = patch_.osc[1].shape ? patch_.osc[1].level : 0;
  uint8_t g2 = patch_.osc[2].shape ? patch_.osc[2].level : 0;
  uint8_t g3 = patch_.sub_level;
  if (g3) {
    RenderSub(patch_.sub_shape, sub_buffer);
  }

  uint8_t fold = patch_.fold << 1;
  uint8_t drive = Clamp7(patch_.drive +
      (U8U8Mul(patch_.vel_drive, velocity_) >> 7)) << 1;
  uint8_t drive_gain = 16 + U8U8MulShift8(U8U8MulShift8(drive, drive), 239);
  ShaperUpdate(fold, drive_gain, false);
  uint8_t page = static_cast<uint8_t>(
      reinterpret_cast<uint16_t>(shaper[shaper_active]) >> 8);

  uint8_t* out = audio_block();
  if (!reverb_active) {
    MixFour(mix_a, mix_b, out, page, g0, g1, g2, g3,
            patch_.noise_level, &noise_state);
    audio_commit_block();
    digital_gain_ = digital_gain_target_;
    return;
  }

  uint8_t* d = reinterpret_cast<uint8_t*>(dry);
  MixFour(mix_a, mix_b, d, page, g0, g1, g2, g3,
          patch_.noise_level, &noise_state);

  // Reverb mode. Per group of 4 samples: digital VCA (gain stepped per group,
  // i.e. at 9.8 kHz), one reverb tick on the group average, then dry +
  // linearly interpolated wet. The wet signal is scaled once per tick.
  Reverb::set_params(128 + ((patch_.reverb_decay * 15) >> 4),
                     255 - ((patch_.reverb_damp * 15) >> 3));
  uint8_t wet_gain = patch_.reverb_mix << 1;
  // Digital VCA gain in 8.8 fixed point, stepped once per group of 4
  // (10 groups per block): increment = delta * 256 / 10, rounded down so it
  // never overshoots; the block end snaps to the target.
  uint16_t dg = static_cast<uint16_t>(digital_gain_) << 8;
  int16_t dg_inc = (static_cast<int16_t>(digital_gain_target_) -
                    static_cast<int16_t>(digital_gain_)) * 25;
  int8_t wet = reverb_last;
  for (uint8_t k = 0; k < kAudioBlockSize / 4; ++k) {
    dg += dg_inc;
    uint8_t g = dg >> 8;
    int8_t y0 = S8U8MulShift8(static_cast<int8_t>(d[0] ^ 0x80), g);
    int8_t y1 = S8U8MulShift8(static_cast<int8_t>(d[1] ^ 0x80), g);
    int8_t y2 = S8U8MulShift8(static_cast<int8_t>(d[2] ^ 0x80), g);
    int8_t y3 = S8U8MulShift8(static_cast<int8_t>(d[3] ^ 0x80), g);
    // Average of 4, from halves so the sum fits 8 bits.
    int8_t avg = ((y0 >> 1) + (y1 >> 1) + (y2 >> 1) + (y3 >> 1)) >> 1;
    int8_t w = S8U8MulShift8(Reverb::Tick(avg), wet_gain);
    int8_t step = (w - wet) >> 2;
    wet += step; *out++ = SatAddOut(y0, wet);
    wet += step; *out++ = SatAddOut(y1, wet);
    wet += step; *out++ = SatAddOut(y2, wet);
    wet = w;     *out++ = SatAddOut(y3, wet);
    d += 4;
  }
  reverb_last = wet;
  digital_gain_ = digital_gain_target_;
  audio_commit_block();
}

/* static */
void Engine::ProcessBlock() {
  UpdateControl();
  RenderOscillators();
  Mix();
}

}  // namespace bass
