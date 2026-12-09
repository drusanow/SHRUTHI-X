// SHRUTHI X firmware: mono voice engine.

#ifndef BASS_ENGINE_H_
#define BASS_ENGINE_H_

#include "avrlib/base.h"
#include "bass/patch.h"
#include "bass/wavetables.h"

namespace bass {

static const uint8_t kFirstWavetableShape = 13;
static const uint8_t kNumShapes = kFirstWavetableShape + kNumWavetables;

class Engine {
 public:
  static void Init();
  static void ProcessBlock();  // renders one 40-sample block into audio_out

  static void NoteOn(uint8_t note, uint8_t velocity);
  static void NoteOff(uint8_t note);
  static void AllNotesOff();
  // Factory preset (bass/presets.cc), index 0..kNumPresets - 1.
  static void LoadPreset(uint8_t index);
  static void PitchBend(uint16_t value);
  static void ModWheel(uint8_t value) { wheel_ = value; }
  static void Aftertouch(uint8_t value) { aftertouch_ = value; }

  static void SetParameter(uint8_t offset, uint8_t value);
  static uint8_t GetParameter(uint8_t offset);

  static const Patch& patch() { return patch_; }
  static Patch* mutable_patch() { return &patch_; }

  // Control voltages for the analog board, updated once per block.
  static uint8_t cutoff() { return cutoff_; }
  static uint8_t resonance() { return resonance_; }
  static uint8_t vca() { return vca_; }
  static uint8_t pvk_routing_byte() {
    // bit 2: low-pass mode; bit 1: overdrive off; bit 0: FM feedback off
    // (bits 1/0 are active-low, as in YAM).
    uint8_t m = patch_.filter_mode;
    return (m & 1 ? 0 : 4) | (m & 2 ? 0 : 2) | (m & 4 ? 0 : 1);
  }
  static uint8_t gate() { return gate_; }
  // Overload guard (main.cc): set when playback is less than one block
  // ahead; the next block then skips the reverb tank (the wet signal holds
  // for 1 ms) instead of the output dropping samples.
  static void set_reverb_shed(uint8_t shed) { reverb_shed_ = shed; }
  static uint8_t reverb_shed_;

 private:
  static void UpdateControl();
  static void RenderOscillators();
  static void Mix();

  static Patch patch_;

  static int16_t pitch_value_;
  static int16_t pitch_target_;
  static int16_t pitch_bend_;
  static int16_t pitch_env_value_;
  static uint8_t velocity_;
  static uint8_t gate_;

  static uint16_t lfo_phase_[kNumLfos];
  static int8_t lfo_value_[kNumLfos];
  static uint8_t lfo_previous_[kNumLfos];
  static int16_t mod_[DST_LAST];   // matrix output per destination
  static uint8_t random_;
  static uint8_t wheel_;
  static uint8_t aftertouch_;
  static int8_t bend_;
  static uint8_t reverb_wet_;

  static uint8_t cutoff_;
  static uint8_t resonance_;
  static uint8_t vca_;
  static uint8_t digital_gain_;
  static uint8_t digital_gain_target_;

  DISALLOW_COPY_AND_ASSIGN(Engine);
};

}  // namespace bass

#endif  // BASS_ENGINE_H_
