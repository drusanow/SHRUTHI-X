// Shruthi BASS firmware: patch definition.
//
// A flat byte struct. Parameters are addressed by their byte offset
// (NRPN number = offset), the same convention as YAM, so the sim tools work.
// Append new fields at the end; never reorder (patches are stored as bytes).
//
// v2 (stage 3): Shruthi-style modulation matrix (8 slots) and two LFOs
// replace the v1 fixed LFO/velocity fields.

#ifndef BASS_PATCH_H_
#define BASS_PATCH_H_

#include "avrlib/base.h"

namespace bass {

static const uint8_t kNumOsc = 3;
static const uint8_t kNumLfos = 2;
static const uint8_t kNumModSlots = 8;

enum LfoShape {
  LFO_TRIANGLE,
  LFO_SINE,
  LFO_SQUARE,
  LFO_SAW_DOWN,
  LFO_SAW_UP,
  LFO_SAMPLE_HOLD,
  LFO_LAST
};

enum FilterMode {
  FILTER_LP,
  FILTER_BP,
  FILTER_LAST
};

// Modulation sources. Bipolar ones swing around 0, unipolar ones go 0..max.
enum ModSource {
  SRC_LFO_1,        // bipolar
  SRC_LFO_2,        // bipolar
  SRC_ENV_FILTER,
  SRC_ENV_AMP,
  SRC_VELOCITY,
  SRC_NOTE,         // bipolar, around C4
  SRC_WHEEL,
  SRC_AFTERTOUCH,
  SRC_BEND,         // bipolar
  SRC_RANDOM,       // new value per note
  SRC_NOISE,        // bipolar, new value per block
  SRC_CONSTANT,     // full scale: a fixed offset set by the amount
  SRC_LAST
};


enum ModDestination {
  DST_NONE,
  DST_PITCH,        // all oscillators
  DST_PITCH_1,
  DST_PITCH_2,
  DST_PITCH_3,
  DST_PARAM,        // all oscillators (wavetable scan, PWM, sync ratio...)
  DST_PARAM_1,
  DST_PARAM_2,
  DST_PARAM_3,
  DST_LEVEL_1,
  DST_LEVEL_2,
  DST_LEVEL_3,
  DST_SUB,
  DST_NOISE,
  DST_CUTOFF,
  DST_RESONANCE,
  DST_DRIVE,
  DST_FOLD,
  DST_VCA,          // depth: amount sets how much the source scales the VCA
  DST_LFO_1_RATE,
  DST_LFO_2_RATE,
  DST_REVERB,
  DST_LAST
};

struct OscPatch {
  uint8_t shape;    // index into the bass shape list (see engine.cc)
  uint8_t param;    // 0..127, shape-dependent (PW, wave position, sync...)
  int8_t range;     // semitones, -24..+24
  int8_t detune;    // fine tune, -64..+63 (≈ ±50 cents)
  uint8_t level;    // 0..127
};

struct LfoPatch {
  uint8_t rate;     // 0..127
  uint8_t shape;    // LfoShape
};

struct ModSlot {
  uint8_t source;   // ModSource
  uint8_t destination;  // ModDestination
  int8_t amount;    // -63..63
};

struct Patch {
  OscPatch osc[kNumOsc];      //  0..14

  uint8_t sub_level;          // 15  0..127, one octave below osc 1
  uint8_t sub_shape;          // 16  0 square, 1 triangle, 2 pulse, 3..5 = -2 oct
  uint8_t noise_level;        // 17

  uint8_t drive;              // 18  0..127 soft clip 1x..16x
  uint8_t fold;               // 19  0..127 wavefolder

  uint8_t cutoff;             // 20  0..127
  uint8_t resonance;          // 21  0..127
  int8_t filter_env;          // 22  -63..63 (fixed route: filter env -> cutoff)
  uint8_t keytrack;           // 23  0..127 (64 = 50%, 127 = 100%)
  uint8_t filter_mode;        // 24  FilterMode (Polivoks LP/BP)

  uint8_t amp_attack;         // 25  amp envelope, 0..127
  uint8_t amp_decay;          // 26
  uint8_t amp_sustain;        // 27
  uint8_t amp_release;        // 28
  uint8_t flt_attack;         // 29  filter envelope
  uint8_t flt_decay;          // 30
  uint8_t flt_sustain;        // 31
  uint8_t flt_release;        // 32

  int8_t pitch_env;           // 33  -63..63 (fixed route, punch)
  uint8_t pitch_decay;        // 34  0..127

  uint8_t glide;              // 35  0..127
  uint8_t legato;             // 36  0 retrigger always, 1 legato

  LfoPatch lfo[kNumLfos];     // 37..40

  uint8_t reverb_mix;         // 41  0 = off (analog VCA), >0 = digital VCA + reverb
  uint8_t reverb_decay;       // 42
  uint8_t reverb_damp;        // 43

  ModSlot mod[kNumModSlots];  // 44..67

  char name[8];               // 68..75
};

static const uint8_t kPatchSize = sizeof(Patch);
static const uint8_t kModMatrixOffset = 44;

}  // namespace bass

#endif  // BASS_PATCH_H_
