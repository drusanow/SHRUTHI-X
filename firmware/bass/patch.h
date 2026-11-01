// Shruthi BASS firmware: patch definition.
//
// A flat byte struct. Parameters are addressed by their byte offset
// (NRPN number = offset), the same convention as YAM, so the sim tools work.
// Append new fields at the end; never reorder (patches are stored as bytes).

#ifndef BASS_PATCH_H_
#define BASS_PATCH_H_

#include "avrlib/base.h"

namespace bass {

static const uint8_t kNumOsc = 3;

enum LfoShape {
  LFO_TRIANGLE,
  LFO_SAW_DOWN,
  LFO_SQUARE,
  LFO_SAMPLE_HOLD,
  LFO_LAST
};

enum FilterMode {
  FILTER_LP,
  FILTER_BP,
  FILTER_LAST
};

struct OscPatch {
  uint8_t shape;    // index into the bass shape list (see engine.cc)
  uint8_t param;    // 0..127, shape-dependent (PW, wave position, sync...)
  int8_t range;     // semitones, -24..+24
  int8_t detune;    // fine tune, -64..+63 (≈ ±50 cents)
  uint8_t level;    // 0..127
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
  int8_t filter_env;          // 22  -63..63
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

  int8_t pitch_env;           // 33  -63..63 semitones*? (punch: start pitch offset)
  uint8_t pitch_decay;        // 34  0..127

  uint8_t glide;              // 35  0..127
  uint8_t legato;             // 36  0 retrigger always, 1 legato (no retrigger, glide only when overlapping)

  uint8_t lfo_rate;           // 37
  uint8_t lfo_shape;          // 38  LfoShape
  int8_t lfo_pitch;           // 39  vibrato depth
  int8_t lfo_param;           // 40  -> osc params (PWM / wavetable scan)
  int8_t lfo_cutoff;          // 41

  uint8_t vel_cutoff;         // 42  velocity -> cutoff
  uint8_t vel_drive;          // 43  velocity -> drive
  uint8_t vel_amp;            // 44  velocity -> level

  uint8_t reverb_mix;         // 45  0 = off (analog VCA), >0 = digital VCA + reverb
  uint8_t reverb_decay;       // 46
  uint8_t reverb_damp;        // 47

  char name[8];               // 48..55
};

static const uint8_t kPatchSize = sizeof(Patch);

}  // namespace bass

#endif  // BASS_PATCH_H_
