// SHRUTHI X firmware: settings and user patches in the ATmega644p's internal
// EEPROM (2 KB).
//
// Layout: 0 magic 'X', 1 layout version, 2.. settings (kSettingsSize bytes),
// then from kUserBase kNumUserSlots patches of kPatchSize bytes. An empty
// slot has 0xff in its first byte (osc 1 shape). A chip that does not carry
// the magic (new, or used by YAM before) is formatted at power-on.
//
// Writes run in the background, one byte per main-loop pass whenever the
// EEPROM is ready (3.4 ms per byte), so saving a patch (~0.3 s) never stops
// the audio. Bytes that already hold the right value are skipped.

#ifndef BASS_STORAGE_H_
#define BASS_STORAGE_H_

#include "avrlib/base.h"
#include "bass/patch.h"
#include "bass/presets.h"

namespace bass {

static const uint8_t kNumUserSlots = 24;
static const uint8_t kNumPrograms = kNumPresets + kNumUserSlots;

enum MidiOut {
  MIDI_OUT_OFF,
  MIDI_OUT_THRU,
  MIDI_OUT_LAST
};

struct Settings {
  uint8_t channel;     // 0 = omni, 1..16
  uint8_t midi_out;    // MidiOut
  uint8_t program_rx;  // program change selects presets
  uint8_t bend_range;  // semitones, 1..12
  int8_t tune;         // 1/128 semitone, -64..63
  int8_t octave;       // -2..2
  uint8_t pot_snap;    // 0 jump, 1 pick up the value first
};
static const uint8_t kSettingsSize = sizeof(Settings);

extern Settings settings;

class Storage {
 public:
  // Reads the settings (formats the EEPROM first if needed). Runs before
  // the audio interrupt starts: formatting blocks for ~0.1 s.
  static void Init();
  // One background EEPROM write step; call from the main loop.
  static void Poll();
  static bool busy() { return write_left_ != 0; }
  // Finishes pending writes now (blocking).
  static void Flush();

  // Applies the settings to the engine and the MIDI thru switch, and queues
  // them for saving.
  static void SettingsChanged();

  // Program n: factory presets first, then the user slots. False if n is
  // out of range or an empty user slot.
  static bool LoadProgram(uint8_t n);
  static bool user_slot_empty(uint8_t slot);
  static void ReadUserName(uint8_t slot, char* name);
  // Queues the current patch for writing to a user slot.
  static void SaveUser(uint8_t slot);

 private:
  static void StartWrite(const uint8_t* src, uint16_t address, uint8_t size);
  static const uint8_t* write_src_;
  static uint16_t write_address_;
  static uint8_t write_left_;
  static bool settings_pending_;
};

}  // namespace bass

#endif  // BASS_STORAGE_H_
