// Twin test: the chorus / flanger loop (bass_fx_mod, AVR asm) against its
// C twin (DelayFx::Mod): random line contents, inputs, advances (including
// steps across the line's wrap), feedback and wet levels.
#include "bass/fx.h"
#ifndef __AVR__
#include <cstdio>
#endif
extern "C" { int8_t bass_reverb_mem[2048] __attribute__((aligned(256))); }
namespace bass {
uint16_t DelayFx::delay_, DelayFx::phase_;
int8_t DelayFx::lp_;
}
static const uint16_t kBlocks = 30;
uint8_t result[kBlocks * 40 + 2048 / 8];
int main() {
  uint16_t lcg = 7;
  for (uint16_t i = 0; i < 2048; ++i) {
    lcg = lcg * 25173 + 13849;
    bass_reverb_mem[i] = lcg >> 8;
  }
  bass_fx_wp = 2030; bass_fx_ri = 2045; bass_fx_rf = 200;
  int8_t y[40];
  for (uint16_t b = 0; b < kBlocks; ++b) {
    for (uint8_t i = 0; i < 40; ++i) {
      lcg = lcg * 25173 + 13849;
      y[i] = b & 8 ? (i & 4 ? 127 : -128) : static_cast<int8_t>(lcg >> 8);
    }
    bass_fx_fb = (b * 37) & 0xff;
    int16_t adv = 256 - 200 + ((b * 23) % 400);
    bass::DelayFx::Mod(y, result + b * 40, adv, (b * 51) & 0xff);
  }
  for (uint16_t i = 0; i < 2048 / 8; ++i) result[kBlocks * 40 + i] = bass_reverb_mem[i * 8 + (i & 7)];
#ifdef __AVR__
  asm volatile("cli\n\tsleep");
#else
  for (uint16_t i = 0; i < sizeof(result); ++i) printf("%02x", result[i]);
  printf("\n");
#endif
}
