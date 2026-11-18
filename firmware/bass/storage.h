// SHRUTHI X firmware: settings and user patches.
//
// Internal EEPROM (ATmega644p, 2 KB): 0 magic 'X', 1 layout version, 2..
// settings (kSettingsSize bytes), then from kUserBase user slots U01-U24
// (kPatchSize bytes each; empty = 0xff in the first byte). A chip that does
// not carry the magic (new, or used by YAM before) is formatted at power-on.
//
// External EEPROM (the Shruthi-1's 24LC64, 8 KB, I2C at 100 kHz as in
// YAM): user slots U25-U80 at 82-byte intervals from address 0 (empty =
// 0xff in the first name byte), magic 'X' + version at 0x1ff0. Formatted at
// power-on if the magic is missing. Without the chip, U25-U80 are "n/a".
//
// All writes run in the background: internal EEPROM one byte per main-loop
// pass whenever the EEPROM is ready (3.4 ms per byte), external EEPROM in
// chunks of up to 16 bytes driven by the TWI interrupt, retried while the
// chip is busy with its 5 ms page write. External reads (patch load, slot
// names for the LOAD page) also run in the background (~8 ms per patch);
// a patch is read into a buffer and copied in one go.

#ifndef BASS_STORAGE_H_
#define BASS_STORAGE_H_

#include "avrlib/base.h"
#include "bass/patch.h"
#include "bass/presets.h"

namespace bass {

static const uint8_t kNumInternalSlots = 24;
static const uint8_t kNumExternalSlots = 56;
static const uint8_t kNumUserSlots = kNumInternalSlots + kNumExternalSlots;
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

enum SlotState {
  SLOT_EMPTY,
  SLOT_USED,
  SLOT_UNKNOWN,  // external slot: name being read (the editor is redrawn)
  SLOT_NA,       // external slot, no external EEPROM
};

class Storage {
 public:
  // Reads the settings, finds the external EEPROM, formats either if
  // needed. Runs before the audio interrupt starts (formatting blocks for up
  // to ~0.4 s, once).
  static void Init();
  // One background step; call from the main loop.
  static void Poll();
  static bool busy() { return write_left_ != 0; }

  // Applies the settings to the MIDI thru switch and queues them for saving.
  static void SettingsChanged();

  // Program n: factory presets first, then the user slots. False if n is
  // out of range or a known-empty slot. An external slot is loaded a few ms
  // later.
  static bool LoadProgram(uint8_t n);
  static uint8_t slot_state(uint8_t slot);
  // Name of a used slot (slot_state() == SLOT_USED).
  static void ReadUserName(uint8_t slot, char* name);
  // Queues the current patch for writing to a user slot.
  static void SaveUser(uint8_t slot);

 private:
  static const uint8_t* write_src_;
  static uint16_t write_address_;
  static uint8_t write_left_;
  static bool write_external_;
  static bool settings_pending_;
  static bool external_present_;
  static uint8_t external_op_;
  static uint8_t chunk_;
  static uint8_t load_slot_;
  static uint8_t name_slot_;
  static bool name_valid_;
  static uint8_t name_[8];
  static uint8_t load_buffer_[kPatchSize];
};

}  // namespace bass

#endif  // BASS_STORAGE_H_
