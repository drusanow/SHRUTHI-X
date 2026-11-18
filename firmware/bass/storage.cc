// SHRUTHI X firmware: settings and user patches in the internal EEPROM and
// the Shruthi-1's external I2C EEPROM.

#include "bass/storage.h"

#include <string.h>

#include "bass/editor.h"
#include "bass/engine.h"

#ifdef __AVR__
#include <avr/eeprom.h>
#include <avr/interrupt.h>
#define EE_READY() eeprom_is_ready()
#define EE_READ(a) eeprom_read_byte(reinterpret_cast<const uint8_t*>(a))
#define EE_WRITE(a, v) eeprom_update_byte(reinterpret_cast<uint8_t*>(a), (v))
#else
// Host / WebAssembly: plain arrays; the web page keeps them in localStorage.
extern "C" {
extern uint8_t bass_eeprom[2048];
extern uint8_t bass_ext_eeprom[8192];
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

// ---- I2C (TWI) transactions with the external EEPROM -----------------------
//
// One transaction at a time: write the 16-bit address, then either write
// len bytes from data, or (repeated start) read len bytes into data. The
// interrupt walks through it; twi_busy clears at the end, twi_ok tells
// whether the chip acknowledged everything (it does not while it is busy
// with a page write).

static volatile uint8_t twi_busy;
static volatile uint8_t twi_ok;

#ifdef __AVR__

static uint8_t twi_step;
static uint8_t twi_read;
static uint16_t twi_address;
static uint8_t* volatile twi_data;
static volatile uint8_t twi_len;

static const uint8_t kTwcrGo = _BV(TWINT) | _BV(TWEN) | _BV(TWIE);

static void TwiStart(uint16_t address, uint8_t* data, uint8_t len,
                     uint8_t read) {
  twi_address = address;
  twi_data = data;
  twi_len = len;
  twi_read = read;
  twi_step = 0;
  twi_ok = 0;
  twi_busy = 1;
  while (TWCR & _BV(TWSTO)) { }  // previous stop condition still going out
  TWCR = kTwcrGo | _BV(TWSTA);
}

ISR(TWI_vect) {
  uint8_t control = kTwcrGo;
  switch (TWSR & 0xf8) {
    case 0x08:  // start sent
      TWDR = 0xa0;  // 0x50, write
      break;
    case 0x10:  // repeated start sent
      TWDR = 0xa1;  // 0x50, read
      break;
    case 0x18:  // address + W acknowledged
    case 0x28:  // data byte acknowledged
      if (twi_step == 0) {
        TWDR = twi_address >> 8;
        twi_step = 1;
      } else if (twi_step == 1) {
        TWDR = twi_address;
        twi_step = 2;
      } else if (twi_read) {
        control |= _BV(TWSTA);
      } else if (twi_len) {
        TWDR = *twi_data++;
        --twi_len;
      } else {
        twi_ok = 1;
        goto stop;
      }
      break;
    case 0x50:  // byte received, acknowledged
      *twi_data++ = TWDR;
      --twi_len;
      // fall through
    case 0x40:  // address + R acknowledged
      if (twi_len > 1) control |= _BV(TWEA);  // the last byte gets no ack
      break;
    case 0x58:  // last byte received
      *twi_data = TWDR;
      twi_ok = 1;
      // fall through
    default:  // not acknowledged (chip busy or absent), bus error
    stop:
      control = _BV(TWINT) | _BV(TWEN) | _BV(TWSTO);
      twi_busy = 0;
      break;
  }
  TWCR = control;
}

#else

static void TwiStart(uint16_t address, uint8_t* data, uint8_t len,
                     uint8_t read) {
  address &= 8191;
  if (read) {
    memcpy(data, bass_ext_eeprom + address, len);
  } else if (memcmp(bass_ext_eeprom + address, data, len)) {
    memcpy(bass_ext_eeprom + address, data, len);
    ++bass_eeprom_writes;
  }
  twi_ok = 1;
  twi_busy = 0;
}

#endif  // __AVR__

// Blocking transaction, for power-on only. Gives up when the chip does not
// answer.
static bool TwiTransfer(uint16_t address, uint8_t* data, uint8_t len,
                        uint8_t read) {
  for (uint8_t attempt = 0; attempt < 16; ++attempt) {
    TwiStart(address, data, len, read);
    uint16_t timeout = 20000;
    while (twi_busy && --timeout) { }
    if (twi_busy) {
#ifdef __AVR__
      TWCR = 0;
#endif
      twi_busy = 0;
      return false;
    }
    if (twi_ok) return true;
    // Not acknowledged: retry for ~16 ms (the chip may be finishing a 5 ms
    // write; an absent chip costs those 16 ms once at power-on).
    for (volatile uint16_t i = 0; i < 1000; ++i) { }
  }
  return false;
}

// ---- Layout -------------------------------------------------------------------

static const uint8_t kMagic = 'X';
static const uint8_t kLayoutVersion = 1;
static const uint16_t kSettingsBase = 2;
static const uint16_t kUserBase = 16;
static const uint16_t kExternalMagic = 0x1ff0;
static const uint8_t kNameOffset = __builtin_offsetof(Patch, name);

enum ExternalOp {
  OP_NONE,
  OP_WRITE,
  OP_LOAD,
  OP_NAME
};

static const Settings default_settings PROGMEM = {
  0, MIDI_OUT_OFF, 1, 2, 0, 0, 0
};

Settings settings;

/* static */ const uint8_t* Storage::write_src_;
/* static */ uint16_t Storage::write_address_;
/* static */ uint8_t Storage::write_left_;
/* static */ bool Storage::write_external_;
/* static */ bool Storage::settings_pending_;
/* static */ bool Storage::external_present_;
/* static */ uint8_t Storage::external_op_;
/* static */ uint8_t Storage::chunk_;
/* static */ uint8_t Storage::load_slot_ = 0xff;
/* static */ uint8_t Storage::name_slot_ = 0xff;
/* static */ bool Storage::name_valid_;
/* static */ uint8_t Storage::name_[8];
/* static */ uint8_t Storage::load_buffer_[kPatchSize];

static inline uint16_t InternalAddress(uint8_t slot) {
  return kUserBase + static_cast<uint16_t>(slot) * kPatchSize;
}

static inline uint16_t ExternalAddress(uint8_t slot) {
  return static_cast<uint16_t>(slot - kNumInternalSlots) * kPatchSize;
}

/* static */
void Storage::Init() {
  memcpy_P(&settings, &default_settings, sizeof(Settings));
  uint8_t* s = reinterpret_cast<uint8_t*>(&settings);
  if (EE_READ(0) != kMagic || EE_READ(1) != kLayoutVersion) {
    // Format: defaults, all user slots empty. Blocking writes are fine
    // here (the audio has not started).
    EE_WRITE(0, kMagic);
    EE_WRITE(1, kLayoutVersion);
    for (uint8_t i = 0; i < kSettingsSize; ++i) {
      EE_WRITE(kSettingsBase + i, s[i]);
    }
    for (uint8_t slot = 0; slot < kNumInternalSlots; ++slot) {
      EE_WRITE(InternalAddress(slot), 0xff);
    }
  } else {
    for (uint8_t i = 0; i < kSettingsSize; ++i) {
      s[i] = EE_READ(kSettingsBase + i);
    }
    // Out-of-range values (should not happen) fall back to the defaults.
    if (settings.channel > 16 || settings.midi_out >= MIDI_OUT_LAST ||
        settings.program_rx > 1 || settings.bend_range - 1 > 11 ||
        settings.tune < -64 || settings.octave + 2 > 4 ||
        settings.pot_snap > 1) {
      memcpy_P(&settings, &default_settings, sizeof(Settings));
    }
  }
  bass_midi_thru = settings.midi_out == MIDI_OUT_THRU;

  // External EEPROM: present if it answers; formatted if it lacks the magic.
#ifdef __AVR__
  TWSR = 0;
  TWBR = (F_CPU / 100000 - 16) / 2;  // 100 kHz, as YAM
#endif
  uint8_t magic[2];
  external_present_ = TwiTransfer(kExternalMagic, magic, 2, 1);
  if (external_present_ && (magic[0] != kMagic || magic[1] != kLayoutVersion)) {
    uint8_t empty = 0xff;
    for (uint8_t slot = kNumInternalSlots; slot < kNumUserSlots; ++slot) {
      TwiTransfer(ExternalAddress(slot) + kNameOffset, &empty, 1, 0);
    }
    magic[0] = kMagic;
    magic[1] = kLayoutVersion;
    external_present_ = TwiTransfer(kExternalMagic, magic, 2, 0);
  }
}

/* static */
void Storage::Poll() {
  if (external_op_) {
    if (twi_busy) return;
    uint8_t op = external_op_;
    external_op_ = OP_NONE;
    if (!twi_ok) {
      // Busy with a page write (or a glitch): the same step is retried on
      // a later pass.
      return;
    }
    if (op == OP_WRITE) {
      write_src_ += chunk_;
      write_address_ += chunk_;
      write_left_ -= chunk_;
    } else if (op == OP_LOAD) {
      if (load_buffer_[kNameOffset] != 0xff) {
        memcpy(Engine::mutable_patch(), load_buffer_, kPatchSize);
      }
      load_slot_ = 0xff;
      Editor::MarkDirty();
    } else {
      name_valid_ = true;
      Editor::MarkDirty();
    }
    return;
  }

  // A pending load goes first; it waits for any save to end (saves copy
  // from the live patch).
  if (load_slot_ != 0xff && !write_left_) {
    TwiStart(ExternalAddress(load_slot_), load_buffer_, kPatchSize, 1);
    external_op_ = OP_LOAD;
    return;
  }
  if (!name_valid_ && name_slot_ != 0xff && !(write_left_ && write_external_)) {
    TwiStart(ExternalAddress(name_slot_) + kNameOffset, name_, 8, 1);
    external_op_ = OP_NAME;
    return;
  }

  if (!write_left_) {
    if (!settings_pending_) return;
    settings_pending_ = false;
    write_src_ = reinterpret_cast<const uint8_t*>(&settings);
    write_address_ = kSettingsBase;
    write_left_ = kSettingsSize;
    write_external_ = false;
  }
  if (write_external_) {
    // Up to 16 bytes, without crossing a 32-byte page.
    uint8_t chunk = 32 - (write_address_ & 31);
    if (chunk > 16) chunk = 16;
    if (chunk > write_left_) chunk = write_left_;
    chunk_ = chunk;
    TwiStart(write_address_, const_cast<uint8_t*>(write_src_), chunk, 0);
    external_op_ = OP_WRITE;
    return;
  }
  if (!EE_READY()) return;
  EE_WRITE(write_address_, *write_src_);
  ++write_address_;
  ++write_src_;
  --write_left_;
}

/* static */
void Storage::SettingsChanged() {
  bass_midi_thru = settings.midi_out == MIDI_OUT_THRU;
  settings_pending_ = true;
}

/* static */
uint8_t Storage::slot_state(uint8_t slot) {
  if (slot < kNumInternalSlots) {
    if (write_left_ && !write_external_ &&
        write_address_ - InternalAddress(slot) < kPatchSize) {
      return SLOT_USED;  // being written
    }
    return EE_READ(InternalAddress(slot)) == 0xff ? SLOT_EMPTY : SLOT_USED;
  }
  if (!external_present_ || slot >= kNumUserSlots) return SLOT_NA;
  if (write_left_ && write_external_ &&
      write_address_ - ExternalAddress(slot) < kPatchSize) {
    return SLOT_USED;
  }
  if (slot != name_slot_) {
    // Read the name in the background (it may wait for a save to finish).
    name_slot_ = slot;
    name_valid_ = false;
  }
  if (!name_valid_) return SLOT_UNKNOWN;
  return name_[0] == 0xff ? SLOT_EMPTY : SLOT_USED;
}

/* static */
void Storage::ReadUserName(uint8_t slot, char* name) {
  if (slot < kNumInternalSlots) {
    uint16_t a = InternalAddress(slot) + kNameOffset;
    for (uint8_t i = 0; i < 8; ++i) {
      name[i] = EE_READ(a + i);
    }
  } else {
    memcpy(name, name_, 8);
  }
  for (uint8_t i = 0; i < 8; ++i) {
    if (name[i] < 32 || name[i] > 126) name[i] = ' ';
  }
}

/* static */
bool Storage::LoadProgram(uint8_t n) {
  if (n < kNumPresets) {
    Engine::LoadPreset(n);
    return true;
  }
  uint8_t slot = n - kNumPresets;
  uint8_t state = slot_state(slot);
  if (state == SLOT_EMPTY || state == SLOT_NA) return false;
  if (slot >= kNumInternalSlots) {
    load_slot_ = slot;  // Poll reads it into the buffer, then copies it
    return true;
  }
  // A save in progress copies from the live patch: let it finish first.
  while (write_left_) Poll();
  uint8_t* p = reinterpret_cast<uint8_t*>(Engine::mutable_patch());
  uint16_t a = InternalAddress(slot);
  for (uint8_t i = 0; i < kPatchSize; ++i) {
    p[i] = EE_READ(a + i);
  }
  return true;
}

/* static */
void Storage::SaveUser(uint8_t slot) {
  if (slot_state(slot) == SLOT_NA) return;
  while (write_left_) Poll();
  write_src_ = reinterpret_cast<const uint8_t*>(Engine::mutable_patch());
  write_external_ = slot >= kNumInternalSlots;
  write_address_ = write_external_ ? ExternalAddress(slot)
                                   : InternalAddress(slot);
  if (write_external_ && slot == name_slot_) {
    memcpy(name_, Engine::patch().name, 8);  // keep the name cache right
    name_valid_ = true;
  }
  write_left_ = kPatchSize;
}

}  // namespace bass
