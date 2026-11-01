// Shruthi BASS firmware: small dense reverb.
//
// Dattorro-style "figure of eight" tank, run at 1/4 of the sample rate
// (9.8 kHz) with 8-bit delay memory and 8-bit saturating arithmetic:
//
//   in -> AP1 -> AP2 -+-> (+ lpR*decay) -> APL ---------> DL -> damp -> lpL
//                     |                                                 |
//                     +-> (+ lpL*decay) -> APR1 -> APR2 -> DR -> damp -> lpR
//   out = (lpL + lpR) / 2
//
// Memory: 4 pages of 256 bytes, page-aligned, sharing one 8-bit write
// pointer that is decremented each tick (the Clouds FxEngine trick, with the
// wrap-around done for free by 8-bit arithmetic). A line occupies
// [wp + base, wp + base + len] within its page, so each access is
// mov/subi/ldi + ld/st = 5 cycles. Allpass gains are 0.5 (shifts).
// Lengths in samples at 9.8 kHz (mutually prime):
//   page 0: AP1 31 @0, AP2 43 @32, APL 127 @76
//   page 1: DL 251
//   page 2: APR1 107 @0, APR2 89 @108
//   page 3: DR 233
// ~180 cycles per tick (about 1.8k cycles per 40-sample block).

#ifndef BASS_REVERB_H_
#define BASS_REVERB_H_

#include "avrlib/base.h"

namespace bass {

static const uint16_t kReverbSize = 1024;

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
    lp_l_ = lp_r_ = 0;
  }

  // decay: 0..255 tank feedback, damp: 0..255 low-pass coefficient
  // (255 = open).
  static void set_params(uint8_t decay, uint8_t damp) {
    decay_ = decay;
    damp_ = damp;
  }

  static int8_t Tick(int8_t input) __attribute__((noinline)) {
    uint8_t wp = write_ptr_;
    int8_t x = input;
    int8_t lpl = lp_l_;
    int8_t lpr = lp_r_;
    uint8_t decay = decay_;
    uint8_t damp = damp_;
    int8_t t, u, diffused;
    asm volatile(
      RVB_HALF("%[x]")
      RVB_ALLPASS(0, 0, 31)
      RVB_ALLPASS(0, 32, 43)
      "mov %[dif], %[x]"              "\n\t"
      // Left branch: diffused + lpR * decay -> APL -> DL -> damping.
      "mulsu %[lpr], %[decay]"        "\n\t"
      RVB_ROUND
      RVB_SATADD("%[x]", "r1")
      "clr r1"                        "\n\t"
      RVB_ALLPASS(0, 76, 127)
      RVB_Z(1, 0)
      "st Z, %[x]"                    "\n\t"
      RVB_Z(1, 251)
      "ld %[t], Z"                    "\n\t"
      RVB_SATSUB("%[t]", "%[lpl]")
      "mulsu %[t], %[damp]"           "\n\t"
      RVB_ROUND
      RVB_SATADD("%[lpl]", "r1")
      // Right branch: diffused + lpL * decay -> APR1 -> APR2 -> DR -> damping.
      "mov %[x], %[dif]"              "\n\t"
      "mulsu %[lpl], %[decay]"        "\n\t"
      RVB_ROUND
      RVB_SATADD("%[x]", "r1")
      "clr r1"                        "\n\t"
      RVB_ALLPASS(2, 0, 107)
      RVB_ALLPASS(2, 108, 89)
      RVB_Z(3, 0)
      "st Z, %[x]"                    "\n\t"
      RVB_Z(3, 233)
      "ld %[t], Z"                    "\n\t"
      RVB_SATSUB("%[t]", "%[lpr]")
      "mulsu %[t], %[damp]"           "\n\t"
      RVB_ROUND
      RVB_SATADD("%[lpr]", "r1")
      "clr r1"                        "\n\t"
      // Output.
      "mov %[x], %[lpl]"              "\n\t"
      RVB_HALF("%[x]")
      "mov %[t], %[lpr]"              "\n\t"
      RVB_HALF("%[t]")
      "add %[x], %[t]"                "\n\t"
      : [x] "+a" (x), [lpl] "+a" (lpl), [lpr] "+a" (lpr),
        [t] "=&a" (t), [u] "=&d" (u), [dif] "=&r" (diffused)
      : [wp] "r" (wp), [decay] "a" (decay), [damp] "a" (damp),
        [mem] "i" (mem_)
      : "r0", "r30", "r31", "memory"
    );
    lp_l_ = lpl;
    lp_r_ = lpr;
    write_ptr_ = wp - 1;
    return x;
  }

 private:
  static int8_t mem_[kReverbSize];
  static uint8_t write_ptr_;
  static int8_t lp_l_, lp_r_;
  static uint8_t decay_, damp_;
};

}  // namespace bass

#endif  // BASS_REVERB_H_
