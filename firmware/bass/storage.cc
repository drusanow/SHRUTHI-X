// SHRUTHI X firmware: settings and user patches in EEPROM.

#include "bass/storage.h"

#include <string.h>

#include "bass/engine.h"

#ifdef __AVR__
#include <avr/eeprom.h>
#define EE_READY() eeprom_is_ready()
#define EE_READ(a) eeprom_read_byte(reinterpret_cast<const uint8_t*>(a))
#define EE_WRITE(a, v) eeprom_update_byte(reinterpret_cast<uint8_t*>(a), (v))
#else
// Host / WebAssembly: a plain array; the web page keeps it in localStorage.
extern "C" {
extern uint8_t bass_eeprom[2048];
extern uint16_t bass_eeprom_writes;
}
#define EE_READY() true
#define EE_READ(a) bass_eeprom[(a) & 2047]
#define EE_WRITE(a, v) do { \
    if (bass_eeprom[(a) & 2047] != (v)) { \
      bass_eeprom[(a) & 2047] = (v); ++bass_eeprom_writes; } } while (0)
#endif

extern "C" {
extern volatile uint8_t bass_midi_thru;
}

namespace bass {

static const uint8_t kMagic = 'X';
static const uint8_t kLayoutVersion = 1;
static const uint16_t kSettingsBase = 2;
static const uint16_t kUserBase = 16;

static const Settings default_settings PROGMEM = {
  0, MIDI_OUT_OFF, 1, 2, 0, 0, 0
};

Settings settings;

/* static */ const uint8_t* Storage::write_src_;
/* static */ uint16_t Storage::write_address_;
/* static */ uint8_t Storage::write_left_;
/* static */ bool Storage::settings_pending_;

static inline uint16_t SlotAddress(uint8_t slot) {
  return kUserBase + static_cast<uint16_t>(slot) * kPatchSize;
}

/* static */
void Storage::Init() {
  memcpy_P(&settings, &default_settings, sizeof(Settings));
  if (EE_READ(0) != kMagic || EE_READ(1) != kLayoutVersion) {
    // Format: defaults, all user slots empty. Blocking writes are fine
    // here (the audio has not started).
    EE_WRITE(0, kMagic);
    EE_WRITE(1, kLayoutVersion);
    const uint8_t* s = reinterpret_cast<const uint8_t*>(&settings);
    for (uint8_t i = 0; i < kSettingsSize; ++i) {
      EE_WRITE(kSettingsBase + i, s[i]);
    }
    for (uint8_t slot = 0; slot < kNumUserSlots; ++slot) {
      EE_WRITE(SlotAddress(slot), 0xff);
    }
  } else {
    uint8_t* s = reinterpret_cast<uint8_t*>(&settings);
    for (uint8_t i = 0; i < kSettingsSize; ++i) {
      s[i] = EE_READ(kSettingsBase + i);
    }
    // Out-of-range values (should not happen) fall back to the defaults.
    if (settings.channel > 16 || settings.midi_out >= MIDI_OUT_LAST ||
        settings.program_rx > 1 || settings.bend_range < 1 ||
        settings.bend_range > 12 || settings.tune < -64 ||
        settings.octave < -2 || settings.octave > 2 || settings.pot_snap > 1) {
      memcpy_P(&settings, &default_settings, sizeof(Settings));
    }
  }
  write_left_ = 0;
  settings_pending_ = false;
  bass_midi_thru = settings.midi_out == MIDI_OUT_THRU;
}

/* static */
void Storage::StartWrite(const uint8_t* src, uint16_t address, uint8_t size) {
  write_src_ = src;
  write_address_ = address;
  write_left_ = size;
}

/* static */
void Storage::Poll() {
  if (!write_left_) {
    if (!settings_pending_) {
      return;
    }
    settings_pending_ = false;
    StartWrite(reinterpret_cast<const uint8_t*>(&settings), kSettingsBase,
               kSettingsSize);
  }
  if (!EE_READY()) {
    return;
  }
  EE_WRITE(write_address_, *write_src_);
  ++write_address_;
  ++write_src_;
  --write_left_;
}

/* static */
void Storage::Flush() {
  while (write_left_ || settings_pending_) {
    Poll();
  }
}

/* static */
void Storage::SettingsChanged() {
  bass_midi_thru = settings.midi_out == MIDI_OUT_THRU;
  settings_pending_ = true;
}

/* static */
bool Storage::user_slot_empty(uint8_t slot) {
  if (slot >= kNumUserSlots) return true;
  if (write_left_ && write_address_ <= SlotAddress(slot) &&
      write_address_ + write_left_ > SlotAddress(slot)) {
    return false;  // being written: will not be empty
  }
  return EE_READ(SlotAddress(slot)) == 0xff;
}

/* static */
void Storage::ReadUserName(uint8_t slot, char* name) {
  uint16_t a = SlotAddress(slot) + __builtin_offsetof(Patch, name);
  for (uint8_t i = 0; i < 8; ++i) {
    char c = EE_READ(a + i);
    name[i] = c < 32 || c > 126 ? ' ' : c;
  }
}

/* static */
bool Storage::LoadProgram(uint8_t n) {
  if (n < kNumPresets) {
    Engine::LoadPreset(n);
    return true;
  }
  uint8_t slot = n - kNumPresets;
  if (slot >= kNumUserSlots) return false;
  // A pending save copies from the live patch: finish it before the patch
  // changes under it.
  Flush();
  if (user_slot_empty(slot)) return false;
  uint8_t* p = reinterpret_cast<uint8_t*>(Engine::mutable_patch());
  uint16_t a = SlotAddress(slot);
  for (uint8_t i = 0; i < kPatchSize; ++i) {
    p[i] = EE_READ(a + i);
  }
  return true;
}

/* static */
void Storage::SaveUser(uint8_t slot) {
  if (slot >= kNumUserSlots) return;
  Flush();
  StartWrite(reinterpret_cast<const uint8_t*>(Engine::mutable_patch()),
             SlotAddress(slot), kPatchSize);
}

}  // namespace bass
