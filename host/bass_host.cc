// SHRUTHI X firmware, host build: the same engine/editor source compiled
// for the host (or WebAssembly) instead of the AVR, driven block by block by
// the caller. Every AVR asm routine has a bit-exact C twin (#else branches),
// so the audio matches the hardware sample for sample, at native speed.
//
// Replaces: main.cc (ISRs, timers) and panel.cc (switch/pot/encoder scan).
// The caller delivers panel events already decoded.

#include "bass/audio_io.h"
#include "bass/editor.h"
#include "bass/engine.h"
#include "bass/midi_handler.h"
#include "bass/reverb.h"
#include "bass/storage.h"
#include "shruthi/display.h"

using namespace bass;

extern "C" {
uint8_t bass_audio_buf[kAudioRingSize];
// On the AVR these sit at fixed addresses (bass/makefile).
int8_t bass_reverb_mem[bass::kReverbSize];
uint8_t bass_shaper[2][256];
volatile uint8_t bass_audio_rd;
volatile uint8_t bass_audio_wr;
volatile uint8_t bass_num_glitches_;
uint8_t bass_midi_buf[32];
volatile uint8_t bass_midi_rd;
volatile uint8_t bass_midi_wr;
volatile uint8_t bass_midi_thru;
// The ATmega644p's EEPROM (settings and user patches). The page fills it
// from localStorage before bass_init and saves it when bass_eeprom_writes
// changes.
uint8_t bass_eeprom[2048];
uint8_t bass_ext_eeprom[8192];   // the 24LC64 (user slots U25-U80)
uint16_t bass_eeprom_writes;
}

namespace shruthi {
Display display;
Lcd lcd;
uint8_t Lcd::cgram_[64];
uint8_t Lcd::address_;
}

static uint32_t host_blocks;
static uint32_t host_last_event_ms;
static uint8_t host_out[kBlock];

namespace avrlib {
// 40 samples per block at 20 MHz / 510.
uint32_t milliseconds() {
  return static_cast<uint32_t>(
      (static_cast<uint64_t>(host_blocks) * 40 * 510) / 20000);
}
}  // namespace avrlib

uint8_t MidiHandler::nrpn_offset_;
uint8_t MidiHandler::nrpn_msb_;
static midi::MidiStreamParser<MidiHandler> midi_parser;

static bool host_refresh;

static void Touch() {
  host_last_event_ms = avrlib::milliseconds();
  host_refresh = true;
}

#define EXPORT extern "C" __attribute__((visibility("default")))

EXPORT void bass_init() {
  host_blocks = 0;
  shruthi::display.Init();
  shruthi::display.status_ = 0;
  Storage::Init();
  Engine::Init();
  Editor::Init();
  Editor::Refresh();
}

// One 40-sample block, then the panel's event/refresh step (the firmware's
// main loop runs that about once per block too).
EXPORT const uint8_t* bass_render() {
  uint8_t w = bass_audio_wr;
  bass_audio_rd = w;  // ring empty: room for a block
  Engine::ProcessBlock();
  for (uint8_t i = 0; i < kBlock; ++i) host_out[i] = bass_audio_buf[w + i];
  ++host_blocks;
  Storage::Poll();
  uint32_t idle = avrlib::milliseconds() - host_last_event_ms;
  if (Editor::Tick(idle > 0xffff ? 0xffff : idle)) host_refresh = true;
  if (host_refresh) {
    Editor::Refresh();
    host_refresh = false;
  }
  return host_out;
}

EXPORT void bass_shed(uint8_t on) { Engine::set_reverb_shed(on); }
EXPORT uint8_t bass_cutoff() { return Engine::cutoff(); }
EXPORT uint8_t bass_resonance() { return Engine::resonance(); }
EXPORT uint8_t bass_vca() { return Engine::vca(); }
EXPORT uint8_t bass_pvk() { return Engine::pvk_routing_byte(); }
EXPORT uint8_t bass_leds() { return Editor::leds(); }
EXPORT const char* bass_lcd() { return shruthi::display.text(); }
// 8 custom characters x 8 rows (5 pixels, bit 4 = left), codes 8..15.
EXPORT const uint8_t* bass_cgram() { return shruthi::lcd.cgram(); }

EXPORT void bass_midi(uint8_t byte) { midi_parser.PushByte(byte); }
EXPORT void bass_switch(uint8_t index) { Editor::OnSwitch(index); Touch(); }
EXPORT void bass_pot(uint8_t index, uint8_t value) { Editor::OnPot(index, value); Touch(); }
EXPORT void bass_encoder(int8_t increment) { Editor::OnEncoder(increment); Touch(); }
EXPORT void bass_click(uint8_t long_press) { Editor::OnClick(long_press); Touch(); }
EXPORT uint8_t bass_get(uint8_t offset) { return Engine::GetParameter(offset); }
EXPORT void bass_set(uint8_t offset, uint8_t value) {
  Engine::SetParameter(offset, value);
  Editor::MarkDirty();
}
EXPORT uint8_t* bass_eeprom_data() { return bass_eeprom; }
EXPORT uint8_t* bass_ext_eeprom_data() { return bass_ext_eeprom; }
EXPORT uint16_t bass_eeprom_count() { return bass_eeprom_writes; }
EXPORT uint8_t bass_gate() { return Engine::gate(); }
