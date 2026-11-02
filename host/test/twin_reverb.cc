// Twin test: the same source built for the AVR (asm) and the host (C twin)
// must produce identical bytes. AVR: run under sim/driver, dump `result`.
#include "bass/reverb.h"
#ifndef __AVR__
#include <cstdio>
#endif
namespace bass {
int8_t Reverb::mem_[kReverbSize] __attribute__((aligned(256)));
uint8_t Reverb::write_ptr_;
int8_t Reverb::lp_l_, Reverb::lp_r_, Reverb::fb_r_;
uint8_t Reverb::decay_, Reverb::damp_;
}
static const uint16_t N = 1200;
uint8_t result[N];
int main() {
  uint16_t lcg = 1;
  bass::Reverb::Clear();
  for (uint16_t i = 0; i < N; ++i) {
    if (i % 300 == 0) bass::Reverb::set_params(128 + (i >> 3), 255 - (i >> 4));
    lcg = lcg * 25173 + 13849;
    int8_t in = i < 400 ? static_cast<int8_t>(lcg >> 8) : (i < 700 ? (i & 32 ? 100 : -100) : 0);
    result[i] = bass::Reverb::Tick(in);
  }
#ifdef __AVR__
  asm volatile("cli\n\tsleep");
#else
  for (uint16_t i = 0; i < N; ++i) printf("%02x", result[i]);
  printf("\n");
#endif
}
