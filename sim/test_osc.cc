// Cycle-count benchmark of Shruthi oscillators, results left in RAM.
#include <avr/io.h>
#include "shruthi/oscillator.h"
using namespace shruthi;

Oscillator osc;
uint8_t sync_in[kAudioBlockSize];
uint8_t sync_out[kAudioBlockSize];
uint8_t buffer[kAudioBlockSize];
static const uint32_t incs[] = {14045UL, 28091UL, 56183UL, 112367UL, 224734UL, 449469UL, 898938UL, 1797877UL};
static const uint8_t shapes[] = {
  WAVEFORM_POLYBLEP_SAW, WAVEFORM_POLYBLEP_PWM, WAVEFORM_POLYBLEP_CSAW,
  WAVEFORM_QUAD_SAW_PAD, WAVEFORM_FM, WAVEFORM_FM_FB, WAVEFORM_VOWEL,
  WAVEFORM_CZ_RESO_PLS_HP, WAVEFORM_WAVETABLE_1,
  WAVEFORM_MORPH, WAVEFORM_SYNC_SAW, WAVEFORM_SYNC_SQUARE,
  WAVEFORM_SINE_FOLD, WAVEFORM_TRIPLE_SAW, WAVEFORM_TRIPLE_SQUARE,
  WAVEFORM_VOSIM };
volatile uint16_t results[2 * sizeof(shapes) + 2];

int main() {
  TCCR1A = 0; TCCR1B = 1;  // clk/1
  results[2 * sizeof(shapes)] = kAudioBlockSize;
  for (uint8_t s = 0; s < sizeof(shapes); ++s) {
    uint16_t worst = 0; uint32_t total = 0; uint16_t n_runs = 0;
    for (uint8_t n = 0; n < sizeof(incs) / 4; ++n) {
      uint24_t i24; i24.integral = incs[n] >> 8; i24.fractional = incs[n] & 0xff;
      for (uint8_t p = 0; p < 128; p += 21) {
        osc.set_parameter(p);
        osc.set_secondary_parameter(24);
        for (uint8_t r = 0; r < 4; ++r) {
          uint16_t t0 = TCNT1;
          osc.Render(shapes[s], 24 + 12 * n, i24, sync_in, sync_out, buffer);
          uint16_t dt = TCNT1 - t0;
          if (r) { if (dt > worst) worst = dt; total += dt; ++n_runs; }
        }
      }
    }
    results[2 * s] = worst; results[2 * s + 1] = total / n_runs;
    results[2 * sizeof(shapes) + 1] = s + 1;
  }
  asm volatile("cli"); asm volatile("sleep");
  for (;;) {}
}
