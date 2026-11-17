// Twin test for the engine's asm helpers (MixFour, VcaGroup, WetGroup,
// SatAddOut, RenderSub, shaper): engine.cc compiled into this TU so its
// file-static functions are reachable. Same bytes on AVR and host.
#include "bass/engine.cc"
#ifndef __AVR__
#include <cstdio>
#endif
extern "C" {
uint8_t bass_audio_buf[kAudioRingSize];
volatile uint8_t bass_audio_rd, bass_audio_wr, bass_num_glitches_;
uint8_t bass_midi_buf[32];
int8_t bass_reverb_mem[bass::kReverbSize] __attribute__((aligned(256)));
uint8_t bass_shaper[2][256] __attribute__((aligned(256)));
volatile uint8_t bass_midi_rd, bass_midi_wr;
}
using namespace bass;
static const uint16_t N = 1800;
uint8_t result[N];
static uint16_t lcg = 7;
static uint8_t R() { lcg = lcg * 25173 + 13849; return lcg >> 8; }
int main() {
  uint16_t k = 0;
  uint8_t a[80], b[80], o[40], ns = 1;
  for (uint8_t rep = 0; rep < 8; ++rep) {
    for (uint8_t i = 0; i < 80; ++i) { a[i] = R(); b[i] = R(); }
    ShaperReset(rep * 30);
    // Every dirt shape, with level and bit reduction (shaper is plain C on
    // both, but the table feeds the MixFour asm).
    ShaperKey key = { static_cast<uint8_t>(rep * 30), static_cast<uint8_t>(16 + rep * 20),
                      static_cast<uint8_t>(rep % DIRT_LAST), static_cast<uint8_t>(40 + rep * 12),
                      static_cast<uint8_t>(rep & 3) };
    ShaperUpdate(key, true);
    MixFour(a, b, o, shaper[shaper_active], R() & 127, R() & 127, R() & 127, R() & 127,
            rep & 1 ? R() & 127 : 0, &ns);
    for (uint8_t i = 0; i < 40; ++i) result[k++] = o[i];
    for (uint8_t gq = 0; gq < kReverbTicks; ++gq) {
      result[k++] = VcaGroup(o + gq * kReverbGroup, R());
      int8_t wet = R(), w = R();
      int16_t delta = static_cast<int16_t>(w) - wet;
      WetGroup(reinterpret_cast<const int8_t*>(o + gq * kReverbGroup), a, static_cast<int16_t>(wet) << 8,
               static_cast<int16_t>(delta * 25 + (delta >> 1)));
      for (uint8_t i = 0; i < kReverbGroup; ++i) result[k++] = a[i];
    }
    for (uint8_t s = 0; s < 4; ++s) {
      RenderSub(s, o);
      for (uint8_t i = 0; i < 20; ++i) result[k++] = o[i * 2];
    }
    for (uint8_t i = 0; i < 8; ++i) result[k++] = SatAddOut(R(), R());
    // Ring modulator (osc 1 x osc 2 in place), including the -128 x -128 edge.
    for (uint8_t i = 0; i < 80; ++i) a[i] = rep == 0 && i < 4 ? 0 : R();
    RingMod(a);
    for (uint8_t i = 40; i < 80; i += 2) result[k++] = a[i];
  }
  result[N - 2] = k >> 8; result[N - 1] = k;
#ifdef __AVR__
  asm volatile("cli\n\tsleep");
#else
  for (uint16_t i = 0; i < N; ++i) printf("%02x", result[i]);
  printf("\n");
#endif
}
