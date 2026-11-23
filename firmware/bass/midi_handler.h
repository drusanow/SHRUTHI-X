// SHRUTHI X firmware: MIDI message handling (shared by the AVR build and
// the host/WebAssembly build).

#ifndef BASS_MIDI_HANDLER_H_
#define BASS_MIDI_HANDLER_H_

#include "avrlib/base.h"
#include "bass/editor.h"
#include "bass/engine.h"
#include "bass/presets.h"
#include "bass/storage.h"
#include "midi/midi.h"

namespace bass {

// MIDI: mono, on the channel set on the MIDI page (or omni). Notes, pitch
// bend, all-notes-off, program change (factory presets, then user slots),
// and NRPN (CC99=0, CC98=patch byte offset, CC6=1 for values >127,
// CC38=value) for remote editing, as in YAM. Soft thru is done byte by byte
// in the receive interrupt (main.cc).
struct MidiHandler : public midi::MidiDevice {
  static uint8_t nrpn_offset_;
  static uint8_t nrpn_msb_;
  static void NoteOn(uint8_t channel, uint8_t note, uint8_t velocity) {
    if (velocity) {
      Engine::NoteOn(note, velocity);
    } else {
      Engine::NoteOff(note);
    }
  }
  static void NoteOff(uint8_t channel, uint8_t note, uint8_t velocity) {
    Engine::NoteOff(note);
  }
  static void PitchBend(uint8_t channel, uint16_t value) {
    Engine::PitchBend(value);
  }
  static void AllNotesOff(uint8_t channel) { Engine::AllNotesOff(); }
  static uint8_t CheckChannel(uint8_t channel) {
    return !settings.channel || channel == settings.channel - 1;
  }
  // Program change n: factory presets 0..33, then user slots.
  static void ProgramChange(uint8_t channel, uint8_t program) {
    if (settings.program_rx && Storage::LoadProgram(program)) {
      Editor::PresetLoaded(program);
    }
  }
  static void Aftertouch(uint8_t channel, uint8_t value) { Engine::Aftertouch(value); }
  static void Aftertouch(uint8_t channel, uint8_t note, uint8_t value) { Engine::Aftertouch(value); }
  static void AllSoundOff(uint8_t channel) { Engine::AllNotesOff(); }
  static void ControlChange(uint8_t channel, uint8_t controller,
                            uint8_t value) {
    switch (controller) {
      case 1: Engine::ModWheel(value); break;
      case 98: nrpn_offset_ = value; nrpn_msb_ = 0; break;
      case 99: break;  // NRPN MSB: always 0 here
      case 6: nrpn_msb_ = value; break;
      case 38:
        Engine::SetParameter(nrpn_offset_, value | (nrpn_msb_ ? 0x80 : 0));
        Editor::MarkDirty();
        nrpn_msb_ = 0;
        break;
      default: Editor::ControlChange(controller, value); break;
    }
  }
};

}  // namespace bass

#endif  // BASS_MIDI_HANDLER_H_
