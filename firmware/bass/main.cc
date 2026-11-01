// Shruthi BASS firmware: entry point, interrupts, MIDI.
//
// Hardware handling (timers, PWM, ISR layout) follows YAM's shruthi.cc. The
// filter board is assumed to be the Polivoks.

#include "avrlib/boot.h"
#include "avrlib/gpio.h"
#include "avrlib/serial.h"
#include "avrlib/timer.h"
#include "bass/editor.h"
#include "bass/engine.h"
#include "bass/panel.h"
#include "midi/midi.h"
#include "shruthi/audio_out.h"
#include "shruthi/display.h"
#include "shruthi/hardware_config.h"

using namespace avrlib;
using namespace bass;
using shruthi::audio_out;
using shruthi::display;
using shruthi::MidiPort;

Serial<MidiPort, 31250, POLLED, POLLED> midi_io;
RingBuffer<SerialInput<MidiPort> > midi_buffer;

PwmOutput<shruthi::kPinVcfCutoffOut> vcf_cutoff_out;
PwmOutput<shruthi::kPinVcfResonanceOut> vcf_resonance_out;
PwmOutput<shruthi::kPinVcaOut> vca_out;
PwmOutput<shruthi::kPinCv1Out> cv_1_out;
PwmOutput<shruthi::kPinCv2Out> cv_2_out;

// MIDI: omni, mono. Notes, pitch bend, all-notes-off, and NRPN (CC99=0,
// CC98=patch byte offset, CC6=1 for values >127, CC38=value) for remote
// editing, as in YAM.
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
  static void AllSoundOff(uint8_t channel) { Engine::AllNotesOff(); }
  static void ControlChange(uint8_t channel, uint8_t controller,
                            uint8_t value) {
    switch (controller) {
      case 98: nrpn_offset_ = value; nrpn_msb_ = 0; break;
      case 6: nrpn_msb_ = value; break;
      case 38:
        Engine::SetParameter(nrpn_offset_, value | (nrpn_msb_ ? 0x80 : 0));
        nrpn_msb_ = 0;
        break;
    }
  }
};
uint8_t MidiHandler::nrpn_offset_;
uint8_t MidiHandler::nrpn_msb_;

midi::MidiStreamParser<MidiHandler> midi_parser;

ISR(TIMER2_OVF_vect) {
  static uint8_t clock_divider_midi = 0;
  static uint8_t clock_divider_ui = 0;
  audio_out.EmitSample();
  --clock_divider_midi;
  if (!clock_divider_midi) {
    if (midi_io.readable()) {
      midi_buffer.NonBlockingWrite(midi_io.ImmediateRead());
    }
    clock_divider_midi = 4;
  }
  --clock_divider_ui;
  if (!clock_divider_ui) {
    clock_divider_ui = 20;
    Timer<1>::Start();  // runs Panel::Poll() in the timer 1 ISR (see YAM)
  }
}

ISR(TIMER1_OVF_vect, ISR_NOBLOCK) {
  Timer<1>::Stop();
  Panel::Poll();
}

void FillAudioBuffer() {
  if (!audio_out.writable_block()) {
    return;
  }
  Engine::ProcessBlock();
  vcf_cutoff_out.Write(Engine::cutoff());
  vcf_resonance_out.Write(Engine::resonance());
  vca_out.Write(Engine::vca());
  if (audio_out.num_glitches()) {
    audio_out.ResetGlitchCounter();
    display.set_status('!');
  }
}

void ProcessMidi() {
  while (midi_buffer.readable()) {
    midi_parser.PushByte(midi_buffer.ImmediateRead());
  }
}

void Init() {
  sei();
  audio_out.Init();
  midi_io.Init();
  Timer<0>::set_prescaler(1);
  Timer<0>::set_mode(TIMER_PWM_PHASE_CORRECT);
  Timer<1>::set_prescaler(1);
  Timer<1>::set_mode(TIMER_PWM_PHASE_CORRECT);
  Timer<2>::set_prescaler(1);
  Timer<2>::set_mode(TIMER_PWM_PHASE_CORRECT);
  vcf_cutoff_out.Init();
  vcf_resonance_out.Init();
  vca_out.Init();
  cv_1_out.Init();
  cv_2_out.Init();
  cv_1_out.Write(0);
  cv_2_out.Write(0);
  Panel::Init();
  Engine::Init();
  Editor::Init();
  Editor::Refresh();
  Timer<2>::Start();
}

int main(void) {
  Init();
  while (1) {
    FillAudioBuffer();
    ProcessMidi();
    Panel::DoEvents();
  }
}
