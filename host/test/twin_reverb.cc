// Twin test: the same source built for the AVR (asm) and the host (C twin)
// must produce identical bytes. AVR: run under sim/driver, dump `result`.
#include "bass/reverb.h"
#ifndef __AVR__
#include <cstdio>
#endif
extern "C" { int8_t bass_reverb_mem[bass::kReverbSize] __attribute__((aligned(256))); }
namespace bass {
uint8_t Reverb::write_ptr_;
int8_t Reverb::lp_1_, Reverb::lp_2_;
uint8_t Reverb::rt_, Reverb::klp_;
uint16_t Reverb::lfo_1_, Reverb::lfo_2_;
uint16_t Reverb::o1_, Reverb::o2_;
}
static const uint16_t N = 1800;
uint8_t result[N];
int main() {
  uint16_t lcg = 1;
  bass::Reverb::Clear();
  for (uint16_t i = 0; i < N; ++i) {
    if (i % 300 == 0) bass::Reverb::set_params(160 + (i >> 5), 255 - (i >> 4));
    lcg = lcg * 25173 + 13849;
    int8_t in = i < 400 ? static_cast<int8_t>(lcg >> 8) : (i < 700 ? (i & 32 ? 127 : -128) : (i < 1500 ? 0 : (i < 1600 ? (int8_t)(i * 7) : 0)));
    if ((i & 3) == 0) bass::Reverb::UpdateLfos();
    result[i] = bass::Reverb::Tick(in);
  }
#ifdef __AVR__
  asm volatile("cli\n\tsleep");
#else
  for (uint16_t i = 0; i < N; ++i) printf("%02x", result[i]);
  printf("\n");
#endif
}
