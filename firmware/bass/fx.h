// SHRUTHI X 1.6: chorus, flanger and echo.
//
// They share the reverb's 2 kB (bass_reverb_mem) as one circular line of
// 2048 8-bit samples, so a patch has one effect at a time (FX type, the
// high nibble of Patch::bits).
//
// Chorus and flanger run at the full rate (39.2 kHz, line = 52 ms). The
// delay (10.6 fixed point, samples) follows a triangle LFO updated once per
// block; within the block the read position glides (it advances by
// 1 - delay step per sample, 8.8) and is read with linear interpolation.
//   chorus:  5..18 ms, rate p1, depth p2, no feedback
//   flanger: 0.1..5 ms, rate p1, feedback p2
// Output: y + d * h / 256 - y * h / 256 (h = wet / 2: at most 50/50, the
// deepest notches), each step saturated.
// The echo runs at the reverb's rate (3.92 kHz, one tick per 10 samples,
// line = 522 ms): time p1 (16..502 ms), feedback p2 through a gentle
// lowpass (each repeat a little darker, like tape). A time change slides
// the delay one tick per block, so the repeats bend in pitch.
//
// The per-sample loop of the chorus / flanger is AVR assembly (engine.cc,
// ~58 cycles per sample) with a bit-exact C twin below; the rest is plain C
// shared by both builds (int is 16 bits on the AVR: every intermediate
// fits int16).

#ifndef BASS_FX_H_
#define BASS_FX_H_

#include "avrlib/base.h"

extern "C" {
extern int8_t bass_reverb_mem[];
// Chorus / flanger state (extern "C": the assembly loop reads it by name).
extern uint16_t bass_fx_wp;   // write position, 0..2047
extern uint16_t bass_fx_ri;   // read position, integer part, 0..2047
extern uint8_t bass_fx_rf;    // read position, fraction
extern uint8_t bass_fx_fb;    // feedback, 0..238
#ifdef __AVR__
void bass_fx_mod(const int8_t* y, uint8_t* out, int16_t advance, uint8_t h);
#endif
}

namespace bass {

enum FxType {
  FX_REVERB,
  FX_CHORUS,
  FX_FLANGER,
  FX_ECHO,
  FX_LAST
};

static const uint16_t kFxLineMask = 0x7ff;
static const uint8_t kFxBlock = 40;

class DelayFx {
 public:
  static int8_t Sat(int16_t v) {
    return v > 127 ? 127 : (v < -128 ? -128 : static_cast<int8_t>(v));
  }

  // Chorus / flanger, once per block: new delay target from the LFO.
  // Returns the read advance per sample (8.8) for the 40 samples.
  static int16_t ModBlock(uint8_t type, uint8_t p1, uint8_t p2) {
    phase_ += 3 + ((static_cast<uint16_t>(p1) * p1) >> 5);
    uint8_t tri = phase_ >> 8;
    tri = tri & 0x80 ? ~tri << 1 : tri << 1;
    uint16_t target;
    if (type == FX_CHORUS) {
      // 196 + 0..506 samples.
      target = 196 + ((static_cast<uint16_t>(tri) * p2) >> 6);
      bass_fx_fb = 0;
    } else {
      // 4 + 0..195 samples.
      target = 4 + ((static_cast<uint16_t>(tri) * 196) >> 8);
      bass_fx_fb = (p2 * 15) >> 3;
    }
    // Delay step per sample (10.6); the read position then advances by
    // 1 - step samples (8.8: 256 - 4 step), exactly.
    int16_t step = static_cast<int16_t>(
        static_cast<uint16_t>(target << 6) - delay_) / kFxBlock;
    delay_ += step * kFxBlock;
    return 256 - (step << 2);
  }

  // Chorus / flanger on a block: y holds the VCA'd dry signal (40 signed
  // samples); out gets unsigned samples.
  static void Mod(const int8_t* y, uint8_t* out, int16_t advance,
                  uint8_t wet) {
#ifdef __AVR__
    bass_fx_mod(y, out, advance, wet >> 1);
#else
    uint16_t wp = bass_fx_wp, ri = bass_fx_ri;
    uint8_t rf = bass_fx_rf;
    const uint8_t fb = bass_fx_fb, h = wet >> 1;
    for (uint8_t n = kFxBlock; n; --n) {
      uint16_t t = rf + static_cast<uint8_t>(advance);
      rf = static_cast<uint8_t>(t);
      ri = (ri + static_cast<int8_t>(static_cast<uint16_t>(advance) >> 8) +
            (t >> 8)) & kFxLineMask;
      int8_t a = bass_reverb_mem[ri];
      int8_t b = bass_reverb_mem[(ri + 1) & kFxLineMask];
      int16_t acc = static_cast<int16_t>(
          a * static_cast<uint8_t>(~rf) + b * rf);
      int8_t d = acc >> 8;
      int8_t x = *y++;
      bass_reverb_mem[wp] = Sat(x + (static_cast<int16_t>(d * fb) >> 8));
      wp = (wp + 1) & kFxLineMask;
      int8_t o = Sat(x + (static_cast<int16_t>(d * h) >> 8));
      o = Sat(o - (static_cast<int16_t>(x * h) >> 8));
      *out++ = static_cast<uint8_t>(o) ^ 0x80;
    }
    bass_fx_wp = wp;
    bass_fx_ri = ri;
    bass_fx_rf = rf;
#endif
  }

  // Echo, once per block.
  static void EchoBlock(uint8_t p1, uint8_t p2) {
    uint16_t target = 64 + p1 * 15;
    if (!delay_) delay_ = target;  // fresh line: start at the set time
    else if (delay_ < target) ++delay_;
    else if (delay_ > target) --delay_;
    bass_fx_fb = (p2 * 15) >> 3;
  }

  // Echo, one tick (10 samples): returns the delayed signal.
  static int8_t EchoTick(int8_t in) {
    uint16_t wp = bass_fx_wp;
    int8_t d = bass_reverb_mem[(wp - delay_) & kFxLineMask];
    lp_ += (d - lp_) >> 1;
    bass_reverb_mem[wp] = Sat(in + ((lp_ * bass_fx_fb) >> 8));
    bass_fx_wp = (wp + 1) & kFxLineMask;
    return d;
  }

  // On a type change (the line is cleared separately).
  static void Reset(uint8_t type) {
    lp_ = 0;
    bass_fx_wp = 0;
    delay_ = type == FX_ECHO ? 0 : (type == FX_CHORUS ? 196 << 6 : 4 << 6);
    // Read position = write position - delay (8.8: delay * 4).
    uint16_t back = delay_ << 2;
    bass_fx_rf = -static_cast<uint8_t>(back);
    bass_fx_ri = (-(back >> 8) - (bass_fx_rf ? 1 : 0)) & kFxLineMask;
  }

 private:
  static uint16_t delay_;
  static uint16_t phase_;
  static int8_t lp_;
};

}  // namespace bass

#endif  // BASS_FX_H_
