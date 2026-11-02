// Shruthi BASS firmware: dark, dense reverb.
//
// Dattorro-style "figure of eight" tank, run at 1/8 of the sample rate
// (4.9 kHz: a dark, ~2.4 kHz band like classic digital reverbs) with 8-bit
// delay memory and 8-bit saturating arithmetic. Each side has two delays with
// damping between them, so the loop is ~130 ms per side:
//
//   in -> AP1 -> AP2 -+-> (+ R*decay) -> APL ---------> DL1 -> damp -> DL2 -> L
//                     |                                                       |
//                     +-> (+ L*decay) -> APR1 -> APR2 -> DR1 -> damp -> DR2 -> R
//   out = (damped L + R) / 2
//
// Memory: 6 pages of 256 bytes (1.5 kB, ~310 ms), page-aligned, sharing one
// 8-bit write pointer that is decremented each tick (the Clouds FxEngine
// trick, with the wrap-around done for free by 8-bit arithmetic). A line
// occupies [wp + base, wp + base + len] within its page, so each access is
// mov/subi/ldi + ld/st = 5 cycles. Allpass gains are 0.5 (shifts).
// Lengths in samples at 4.9 kHz (mutually prime):
//   page 0: AP1 37 @0, AP2 53 @38, APL 149 @92
//   page 1: DL1 251      page 2: DL2 241
//   page 3: APR1 113 @0, APR2 131 @114
//   page 4: DR1 239      page 5: DR2 223
// ~220 cycles per tick, 5 ticks per block (~1.1k cycles per block).

#ifndef BASS_REVERB_H_
#define BASS_REVERB_H_

#include "avrlib/base.h"

namespace bass {

static const uint16_t kReverbSize = 1536;

// Address of line sample (page p, offset k from the write pointer) in Z.
#define RVB_Z(p, k) \
  "mov r30, %[wp]"                    "\n\t" \
  "subi r30, lo8(-(" #k "))"          "\n\t" \
  "ldi r31, hi8(%[mem] + " #p " * 256)" "\n\t"

// a += b, saturating (b may be r1). On overflow both had b's sign.
#define RVB_SATADD(a, b) \
  "add " a ", " b                     "\n\t" \
  "brvc 1f"                           "\n\t" \
  "ldi " a ", 0x7f"                   "\n\t" \
  "sbrc " b ", 7"                     "\n\t" \
  "ldi " a ", 0x80"                   "\n\t" \
  "1:"                                "\n\t"

// a -= b, saturating. On overflow the true result has the sign opposite to b.
#define RVB_SATSUB(a, b) \
  "sub " a ", " b                     "\n\t" \
  "brvc 1f"                           "\n\t" \
  "ldi " a ", 0x7f"                   "\n\t" \
  "sbrs " b ", 7"                     "\n\t" \
  "ldi " a ", 0x80"                   "\n\t" \
  "1:"                                "\n\t"

// High byte of a mulsu product, truncated toward zero. Floor biases the
// tank negative (a DC fixed point); round-to-nearest lets small values
// circulate forever (k * 0.92 rounds back to k for k <= 6). Toward zero,
// every pass through a gain < 1 strictly shrinks the magnitude, so tails
// decay to true silence.
#define RVB_ROUND \
  "tst r0"                            "\n\t" \
  "breq 1f"                           "\n\t" \
  "sbrc r1, 7"                        "\n\t" \
  "inc r1"                            "\n\t" \
  "1:"                                "\n\t"

// a /= 2, rounding toward zero (floor would bias the loop negative).
// Requires r1 == 0.
#define RVB_HALF(a) \
  "asr " a                            "\n\t" \
  "sbrc " a ", 7"                     "\n\t" \
  "adc " a ", r1"                     "\n\t"

// Allpass, g = 0.5: v = x - d/2 -> memory; x = d + v/2. Requires r1 == 0.
#define RVB_ALLPASS(p, base, len) \
  RVB_Z(p, base + len) \
  "ld %[u], Z"                        "\n\t" \
  "mov %[t], %[u]"                    "\n\t" \
  RVB_HALF("%[t]") \
  RVB_SATSUB("%[x]", "%[t]") \
  RVB_Z(p, base) \
  "st Z, %[x]"                        "\n\t" \
  RVB_HALF("%[x]") \
  RVB_SATADD("%[x]", "%[u]")

class Reverb {
 public:
  static void Clear() {
    for (uint16_t i = 0; i < kReverbSize; ++i) mem_[i] = 0;
    lp_l_ = lp_r_ = fb_r_ = 0;
  }

  // decay: 0..255 tank feedback, damp: 0..255 low-pass coefficient
  // (255 = open).
  static void set_params(uint8_t decay, uint8_t damp) {
    decay_ = decay;
    damp_ = damp;
  }

  static int8_t Tick(int8_t input) __attribute__((noinline)) {
    uint8_t wp = write_ptr_;
    int8_t x = input;     // full level in: tails stay above the 8-bit floor longer
    int8_t lpl = lp_l_;
    int8_t lpr = lp_r_;
    int8_t fbr = fb_r_;   // right tank output from the previous tick
    uint8_t decay = decay_;
    uint8_t damp = damp_;
#ifdef __AVR__
    int8_t t, u, diffused;
    asm volatile(
      RVB_ALLPASS(0, 0, 37)
      RVB_ALLPASS(0, 38, 53)
      "mov %[dif], %[x]"              "\n\t"
      // Left: diffused + R * decay -> APL -> DL1 -> damping -> DL2.
      "mulsu %[fbr], %[decay]"        "\n\t"
      RVB_ROUND
      RVB_SATADD("%[x]", "r1")
      "clr r1"                        "\n\t"
      RVB_ALLPASS(0, 92, 149)
      RVB_Z(1, 0)
      "st Z, %[x]"                    "\n\t"
      RVB_Z(1, 251)
      "ld %[t], Z"                    "\n\t"
      RVB_SATSUB("%[t]", "%[lpl]")
      "mulsu %[t], %[damp]"           "\n\t"
      RVB_ROUND
      RVB_SATADD("%[lpl]", "r1")
      "clr r1"                        "\n\t"
      RVB_Z(2, 0)
      "st Z, %[lpl]"                  "\n\t"
      RVB_Z(2, 241)
      "ld %[u], Z"                    "\n\t"   // u = left tank output
      // Right: diffused + L * decay -> APR1 -> APR2 -> DR1 -> damping -> DR2.
      "mov %[x], %[dif]"              "\n\t"
      "mov %[t], %[u]"                "\n\t"
      "mulsu %[t], %[decay]"          "\n\t"
      RVB_ROUND
      RVB_SATADD("%[x]", "r1")
      "clr r1"                        "\n\t"
      RVB_ALLPASS(3, 0, 113)
      RVB_ALLPASS(3, 114, 131)
      RVB_Z(4, 0)
      "st Z, %[x]"                    "\n\t"
      RVB_Z(4, 239)
      "ld %[t], Z"                    "\n\t"
      RVB_SATSUB("%[t]", "%[lpr]")
      "mulsu %[t], %[damp]"           "\n\t"
      RVB_ROUND
      RVB_SATADD("%[lpr]", "r1")
      "clr r1"                        "\n\t"
      RVB_Z(5, 0)
      "st Z, %[lpr]"                  "\n\t"
      RVB_Z(5, 223)
      "ld %[fbr], Z"                  "\n\t"
      // Output: damped left + delayed right, for density.
      "mov %[x], %[lpl]"              "\n\t"
      RVB_HALF("%[x]")
      "mov %[t], %[fbr]"              "\n\t"
      RVB_HALF("%[t]")
      "add %[x], %[t]"                "\n\t"
      : [x] "+a" (x), [lpl] "+a" (lpl), [lpr] "+a" (lpr), [fbr] "+a" (fbr),
        [t] "=&a" (t), [u] "=&d" (u), [dif] "=&r" (diffused)
      : [wp] "r" (wp), [decay] "a" (decay), [damp] "a" (damp),
        [mem] "i" (mem_)
      : "r0", "r30", "r31", "memory"
    );
#else
    // Host twin of the asm above (bit-exact): 8-bit saturating arithmetic,
    // halving and products truncated toward zero.
    int8_t (*mem)[256] = reinterpret_cast<int8_t (*)[256]>(mem_);
    struct Op {
      static int8_t sat(int16_t v) { return v > 127 ? 127 : (v < -128 ? -128 : v); }
      static int8_t half(int8_t v) { return v / 2; }
      static int8_t mul(int8_t a, uint8_t b) {
        int16_t p = a * b;
        int8_t hi = static_cast<int8_t>(static_cast<uint16_t>(p) >> 8);
        if ((p & 0xff) && hi < 0) ++hi;
        return hi;
      }
    };
    uint8_t w = wp;
    #define RVB_AP(pg, base, len) { \
      int8_t d = mem[pg][static_cast<uint8_t>(w + (base) + (len))]; \
      x = Op::sat(x - Op::half(d)); \
      mem[pg][static_cast<uint8_t>(w + (base))] = x; \
      x = Op::sat(Op::half(x) + d); }
    RVB_AP(0, 0, 37)
    RVB_AP(0, 38, 53)
    int8_t dif = x;
    x = Op::sat(x + Op::mul(fbr, decay));
    RVB_AP(0, 92, 149)
    mem[1][w] = x;
    int8_t t = mem[1][static_cast<uint8_t>(w + 251)];
    t = Op::sat(t - lpl);
    lpl = Op::sat(lpl + Op::mul(t, damp));
    mem[2][w] = lpl;
    int8_t u = mem[2][static_cast<uint8_t>(w + 241)];
    x = Op::sat(dif + Op::mul(u, decay));
    RVB_AP(3, 0, 113)
    RVB_AP(3, 114, 131)
    mem[4][w] = x;
    t = mem[4][static_cast<uint8_t>(w + 239)];
    t = Op::sat(t - lpr);
    lpr = Op::sat(lpr + Op::mul(t, damp));
    mem[5][w] = lpr;
    fbr = mem[5][static_cast<uint8_t>(w + 223)];
    x = static_cast<int8_t>(Op::half(lpl) + Op::half(fbr));
    #undef RVB_AP
#endif
    lp_l_ = lpl;
    lp_r_ = lpr;
    fb_r_ = fbr;
    write_ptr_ = wp - 1;
    return x;
  }

 private:
  static int8_t mem_[kReverbSize];
  static uint8_t write_ptr_;
  static int8_t lp_l_, lp_r_, fb_r_;
  static uint8_t decay_, damp_;
};

}  // namespace bass

#endif  // BASS_REVERB_H_
