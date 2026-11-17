// Shruthi BASS firmware: entry point, interrupts, MIDI.
//
// Hardware handling (timers, PWM, ISR layout) follows YAM's shruthi.cc. The
// filter board is assumed to be the Polivoks.

#include "avrlib/boot.h"
#include "avrlib/gpio.h"
#include "avrlib/serial.h"
#include "avrlib/timer.h"
#include "bass/audio_io.h"
#include "bass/editor.h"
#include "bass/engine.h"
#include "bass/panel.h"
#include "bass/storage.h"
#include "shruthi/display.h"
#include "shruthi/hardware_config.h"

using namespace avrlib;
using namespace bass;
using shruthi::display;
using shruthi::MidiPort;

Serial<MidiPort, 31250, POLLED, POLLED> midi_io;  // UART setup only

PwmOutput<shruthi::kPinVcoOut> vco_out;

PwmOutput<shruthi::kPinVcfCutoffOut> vcf_cutoff_out;
PwmOutput<shruthi::kPinVcfResonanceOut> vcf_resonance_out;
PwmOutput<shruthi::kPinVcaOut> vca_out;
PwmOutput<shruthi::kPinCv1Out> cv_1_out;
PwmOutput<shruthi::kPinCv2Out> cv_2_out;

#include "bass/midi_handler.h"

uint8_t MidiHandler::nrpn_offset_;
uint8_t MidiHandler::nrpn_msb_;

midi::MidiStreamParser<MidiHandler> midi_parser;

// Buffers shared with the sample ISR (see audio_io.h). The buffers sit at
// aligned addresses, so base + index is carry-free and the ISR can address
// them with one subi.
extern "C" {
// bass_audio_buf and bass_midi_buf are at fixed addresses (bass/makefile).
volatile uint8_t bass_audio_rd;
volatile uint8_t bass_audio_wr;
volatile uint8_t bass_num_glitches_;
volatile uint8_t bass_midi_rd;
volatile uint8_t bass_midi_wr;
uint8_t bass_div_ui = 1;
volatile uint8_t bass_midi_thru;
}

// 39 kHz sample ISR, hand-written to save only the 5 registers it uses
// (the C version pushed/popped ~12). Every sample: write the next sample to
// OCR1B (0x8a). Every 20th: enable the timer 1 overflow interrupt (TIMSK1
// 0x6f), which runs the UI poll outside this ISR (same trick as YAM). MIDI
// input has its own receive interrupt, so it costs nothing between bytes.
ISR(TIMER2_OVF_vect, ISR_NAKED) {
  asm volatile(
    "push r24"                          "\n\t"
    "in r24, __SREG__"                  "\n\t"
    "push r24"                          "\n\t"
    "push r25"                          "\n\t"
    "push r30"                          "\n\t"
    "push r31"                          "\n\t"
    // Audio.
    "lds r24, bass_audio_rd"            "\n\t"
    "lds r25, bass_audio_wr"            "\n\t"
    "cp r24, r25"                       "\n\t"
    "breq 1f"                           "\n\t"
    "mov r30, r24"                      "\n\t"
    "ldi r31, hi8(bass_audio_buf)"      "\n\t"
    "subi r30, lo8(-(bass_audio_buf))"  "\n\t"
    "ld r25, Z"                         "\n\t"
    "sts 0x8a, r25"                     "\n\t"
    "inc r24"                           "\n\t"
    "cpi r24, 120"                      "\n\t"
    "brne 0f"                           "\n\t"
    "clr r24"                           "\n\t"
    "0: sts bass_audio_rd, r24"         "\n\t"
    "rjmp 2f"                           "\n\t"
    "1: lds r24, bass_num_glitches_"    "\n\t"
    "inc r24"                           "\n\t"
    "sts bass_num_glitches_, r24"       "\n\t"
    // UI poll trigger, every 20 samples.
    "2: lds r24, bass_div_ui"           "\n\t"
    "dec r24"                           "\n\t"
    "brne 5f"                           "\n\t"
    "lds r25, 0x6f"                     "\n\t"
    "ori r25, 1"                        "\n\t"
    "sts 0x6f, r25"                     "\n\t"
    "ldi r24, 20"                       "\n\t"
    "5: sts bass_div_ui, r24"           "\n\t"
    "pop r31"                           "\n\t"
    "pop r30"                           "\n\t"
    "pop r25"                           "\n\t"
    "pop r24"                           "\n\t"
    "out __SREG__, r24"                 "\n\t"
    "pop r24"                           "\n\t"
    "reti"                              "\n\t"
  );
}

ISR(USART0_RX_vect) {
  uint8_t w = bass_midi_wr;
  uint8_t byte = UDR0;
  bass_midi_buf[w] = byte;
  bass_midi_wr = (w + 1) & 0x1f;
  // Soft thru: in and out run at the same rate, so the transmit register is
  // always free again by the time the next byte has arrived.
  if (bass_midi_thru && (UCSR0A & _BV(UDRE0))) {
    UDR0 = byte;
  }
}

ISR(TIMER1_OVF_vect, ISR_NOBLOCK) {
  Timer<1>::Stop();
  Panel::Poll();
}

void FillAudioBuffer() {
  if (!audio_writable_block()) {
    return;
  }
  // Samples still queued for playback (the ring holds up to 80 when a block
  // is due); under one block left means the last blocks overran.
  uint8_t queued = bass_audio_wr - bass_audio_rd;
  if (queued >= kAudioRingSize) queued += kAudioRingSize;
  Engine::set_reverb_shed(queued < kBlock);
  Engine::ProcessBlock();
  vcf_cutoff_out.Write(Engine::cutoff());
  vcf_resonance_out.Write(Engine::resonance());
  vca_out.Write(Engine::vca());
  if (bass_num_glitches_) {
    bass_num_glitches_ = 0;
    display.set_status('!');
  }
}

void ProcessMidi() {
  uint8_t r = bass_midi_rd;
  while (r != bass_midi_wr) {
    midi_parser.PushByte(bass_midi_buf[r]);
    r = (r + 1) & 0x1f;
  }
  bass_midi_rd = r;
}

void Init() {
  sei();
  vco_out.Init();
  midi_io.Init();
  UCSR0B |= _BV(RXCIE0);  // MIDI bytes arrive through USART0_RX_vect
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
  Storage::Init();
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
    Storage::Poll();
  }
}
