// Shruthi BASS firmware: mono voice engine.

#include "bass/engine.h"

#include <string.h>

#include "avrlib/op.h"
#include "avrlib/random.h"
#include "avrlib/resources_manager.h"
#include "bass/reverb.h"
#include "shruthi/audio_out.h"
#include "shruthi/envelope.h"
#include "shruthi/note_stack.h"
#include "shruthi/oscillator.h"
#include "shruthi/resources.h"
#include "shruthi/sub_oscillator.h"

using namespace avrlib;

namespace bass {

using shruthi::audio_out;
using shruthi::kAudioBlockSize;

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
  // Wavetables (placeholders until the band-limited set lands).
  shruthi::WAVEFORM_WAVETABLE_1,
  shruthi::WAVEFORM_WAVETABLE_2,
  shruthi::WAVEFORM_WAVETABLE_3,
  shruthi::WAVEFORM_WAVETABLE_4,
  shruthi::WAVEFORM_WAVETABLE_5,
  shruthi::WAVEFORM_WAVETABLE_6,
  shruthi::WAVEFORM_WAVETABLE_7,
  shruthi::WAVEFORM_WAVETABLE_8,
  shruthi::WAVEFORM_WAVETABLE_9,
};

// Cubic soft-clip curve 1.5u - 0.5u^3, u in [-1, 1), as signed samples.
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
shruthi::SubOscillator sub_osc;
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
static int8_t reverb_last;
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
        sub_osc.set_increment(U24ShiftRight(PitchToIncrement(base)));
      }
      continue;
    }
    int16_t pitch = base + (static_cast<int16_t>(o.range) << 7) + (o.detune << 1);
    if (pitch < (12 << 7)) pitch = 12 << 7;
    uint24_t increment = PitchToIncrement(pitch);
    if (i == 0) {
      sub_osc.set_increment(U24ShiftRight(increment));
    }
    osc[i].set_parameter(Clamp7(o.param + (S8S8Mul(patch_.lfo_param, lfo_value_) >> 7)));
    osc[i].Render(
        pgm_read_byte(shape_map + shape),
        U15ShiftRight7(pitch),
        increment,
        sync_none,
        sync_out,
        osc_buffer[i]);
  }
}

// Sums 4 sources (u8 samples, s8 contributions = (x - 128) * gain / 256) and
// saturates to s8. Inactive sources have gain 0, so their buffer content is
// irrelevant. ~45 cycles per sample.
static inline void MixFour(
    const uint8_t* a, const uint8_t* b, int8_t* out,
    uint8_t g0, uint8_t g1, uint8_t g2, uint8_t g3) {
  uint8_t n = kAudioBlockSize;
  uint8_t t, u, lo, hi;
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
    "st X+, %[lo]"          "\n\t"
    "dec %[n]"              "\n\t"
    "brne 1b"               "\n\t"
    "clr r1"                "\n\t"
    : [a] "+r" (a), [b] "+r" (b), [out] "+x" (out), [n] "+r" (n),
      [t] "=&a" (t), [u] "=&a" (u), [lo] "=&d" (lo), [hi] "=&r" (hi)
    : [g0] "a" (g0), [g1] "a" (g1), [g2] "a" (g2), [g3] "a" (g3)
    : "r0", "r30", "r31", "memory"
  );
}

/* static */
void Engine::Mix() {
  // Gains are level (0..127): each source contributes at most half scale, so
  // the mixer reaches full scale with two sources at full level and
  // saturates (softly, see below) beyond.
  uint8_t g0 = patch_.osc[0].shape ? patch_.osc[0].level : 0;
  uint8_t g1 = patch_.osc[1].shape ? patch_.osc[1].level : 0;
  uint8_t g2 = patch_.osc[2].shape ? patch_.osc[2].level : 0;
  uint8_t g3 = patch_.sub_level;
  if (g3) {
    sub_osc.Render(patch_.sub_shape, sub_buffer, 255);
  }
  MixFour(mix_a, mix_b, dry, g0, g1, g2, g3);

  uint8_t noise_gain = patch_.noise_level;
  uint8_t fold = patch_.fold << 1;
  uint8_t drive = Clamp7(patch_.drive +
      (U8U8Mul(patch_.vel_drive, velocity_) >> 7)) << 1;
  uint8_t drive_gain = 16 + U8U8MulShift8(U8U8MulShift8(drive, drive), 239);
  uint16_t fold_gain = 128 + (static_cast<uint16_t>(fold) << 2);

  // Optional pass: noise, fold, drive (skipped entirely when unused).
  if (noise_gain || fold || drive_gain != 16) {
    uint8_t noise = Random::GetByte();
    int8_t* d = dry;
    for (uint8_t i = 0; i < kAudioBlockSize; ++i) {
      int8_t x = *d;
      if (noise_gain) {
        noise = (noise * 73) + 1;
        int16_t v = x + S8U8MulShift8(static_cast<int8_t>(noise), noise_gain);
        x = v > 127 ? 127 : (v < -128 ? -128 : v);
      }
      if (fold) {
        uint16_t w = static_cast<uint16_t>(
            static_cast<int16_t>(x) * fold_gain) + 0x4000;
        if (w & 0x8000) w = ~w;
        x = static_cast<uint8_t>(static_cast<uint16_t>(w << 1) >> 8) - 128;
      }
      if (drive_gain != 16) {
        int16_t y = S8U8Mul(x, drive_gain);  // soft clip input is y / 16
        if (y >= 2032) {
          x = 127;
        } else if (y < -2032) {
          x = -128;
        } else {
          uint8_t lo = static_cast<uint8_t>(y);
          uint8_t hi = static_cast<uint8_t>(static_cast<uint16_t>(y) >> 8);
          x = static_cast<int8_t>((U8Swap4(hi) & 0xf0) | (U8Swap4(lo) & 0x0f));
        }
      }
      *d++ = x;
    }
  }

  if (!reverb_active) {
    // Soft clip and output.
    const int8_t* d = dry;
    for (uint8_t i = 0; i < kAudioBlockSize; ++i) {
      uint8_t out = pgm_read_byte(soft_clip + static_cast<uint8_t>(*d++ ^ 0x80));
      audio_out.Overwrite(out ^ 0x80);
    }
    digital_gain_ = digital_gain_target_;
    return;
  }

  // Reverb mode. Per group of 4 samples: soft clip + digital VCA (gain
  // interpolated across the block), one reverb tick on the group average,
  // then dry + linearly interpolated wet. The wet signal is scaled once per
  // tick, not per sample.
  Reverb::set_params(128 + ((patch_.reverb_decay * 15) >> 4),
                     255 - ((patch_.reverb_damp * 15) >> 3));
  uint8_t wet_gain = patch_.reverb_mix << 1;
  uint16_t dg = static_cast<uint16_t>(digital_gain_) << 8;
  int16_t dg_step = (static_cast<int16_t>(digital_gain_target_) -
                     static_cast<int16_t>(digital_gain_)) * 6;  // ~256/40
  int16_t wet = reverb_last;  // scaled wet, 8.0 fixed point in an int16
  int8_t* d = dry;
  for (uint8_t k = 0; k < kAudioBlockSize / 4; ++k) {
    int16_t sum = 0;
    for (uint8_t j = 0; j < 4; ++j) {
      int8_t y = pgm_read_byte(soft_clip + static_cast<uint8_t>(d[j] ^ 0x80));
      y = S8U8MulShift8(y, dg >> 8);
      dg += dg_step;
      d[j] = y;
      sum += y;
    }
    int8_t w = S8U8MulShift8(Reverb::Tick(sum >> 2), wet_gain);
    int8_t step = (w - static_cast<int8_t>(wet)) >> 2;
    for (uint8_t j = 0; j < 4; ++j) {
      wet += step;
      int16_t o = *d++ + wet;
      if (o > 127) o = 127;
      if (o < -128) o = -128;
      audio_out.Overwrite(static_cast<uint8_t>(o) ^ 0x80);
    }
    wet = w;
  }
  reverb_last = wet;
  digital_gain_ = digital_gain_target_;
}

/* static */
void Engine::ProcessBlock() {
  UpdateControl();
  RenderOscillators();
  Mix();
}

}  // namespace bass
