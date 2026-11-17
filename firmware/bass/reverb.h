// Shruthi BASS firmware: big, dense reverb after Mutable Instruments'.
//
// Same topology and proportions as the reverb in Clouds / Rings / Elements
// (pichenettes/eurorack, */dsp/fx/reverb.h): Griesinger's tank from the
// Dattorro paper. Four allpass diffusers on the input (g = 0.625), then one
// figure-of-eight loop of 2 x (lowpass -> 2 allpasses -> long delay). AP1 is
// smeared by a 0.5 Hz LFO and the long delay that closes the loop is read
// through a 0.3 Hz LFO (the slow chorus that keeps the tail from ringing).
//
//  in -> AP1~ -> AP2 -> AP3 -> AP4 -+-> (+ DEL2~ * rt) -> LP -> DAP1A -> DAP1B -> DEL1 -+-> L
//                                   +-> (+ DEL1  * rt) -> LP -> DAP2A -> DAP2B -> DEL2 -+-> R
//  out = (L + R) / 2
//
// It runs at 1/10 of the sample rate (3.92 kHz, 4 ticks per 40-sample block)
// with the MI line lengths scaled to that rate (x 0.1225), so the loop is
// 470 ms (MI: 483 ms). Memory: 8 pages of 8-bit samples (2 kB) at a fixed
// address (bass/makefile), one 8-bit write pointer decremented per tick; a
// line [wp + base, wp + base + len] lives in one page, and the two long
// delays are cascades of segments.
//
//   page 0: AP1 14 @0, AP2 20 @15, AP3 30 @36, AP4 49 @67, DEL2c 61 @117,
//           DEL1b 76 @179
//   page 1: DAP1A 203 @0, DEL1c 51 @204    page 2: DAP1B 250
//   page 3: DAP2A 234    page 4: DAP2B 204
//   DEL1 = page 5 (255) + DEL1b + DEL1c = 382
//   DEL2 = page 6 (255) + page 7 (255) + DEL2c = 571, read by the LFO at 558..570
//
// Arithmetic: 8-bit saturating. Allpass and lowpass products are rounded to
// nearest; only the loop gain (rt) truncates toward zero. Truncating every
// product (the stage-3 tank) threw away half of the energy of small
// signals, so tails died at -25 dB; rounding keeps them, and the truncating
// loop gain still guarantees that every tail decays to exact zero (dither or
// error feedback on the loop gain leave a +-1 LSB hiss: the rounded
// allpasses keep it alive). The input goes in at full level for resolution;
// loud sustained notes saturate the loop slightly.

#ifndef BASS_REVERB_H_
#define BASS_REVERB_H_

#include "avrlib/base.h"
#include "shruthi/resources.h"

extern "C" {
// 8 x 256 bytes, 256-aligned (AVR: fixed address, see bass/makefile).
extern int8_t bass_reverb_mem[];
}

namespace bass {

static const uint8_t kReverbPages = 8;
static const uint16_t kReverbSize = kReverbPages * 256;
static const uint8_t kReverbDiffusion = 160;   // 0.625, as on the MI modules
// Tank ticks per audio block, and samples per tick.
static const uint8_t kReverbTicks = 4;
static const uint8_t kReverbGroup = 10;

#ifdef __AVR__
// Address of line sample (page p, offset k from the write pointer r26) in Z.
#define RVB_Z(p, k) \
  "mov r30, r26"                      "\n\t" \
  "subi r30, lo8(-(" #k "))"          "\n\t" \
  "ldi r31, hi8(bass_reverb_mem + " #p " * 256)" "\n\t"
#define RVB_LD(r, p, k) RVB_Z(p, k) "ld " r ", Z" "\n\t"
#define RVB_ST(r, p, k) RVB_Z(p, k) "st Z, " r "\n\t"

// a += b / a -= b, saturating (b may be r1).
#define RVB_SATADD(a, b) \
  "add " a ", " b                     "\n\t" \
  "brvc 1f"                           "\n\t" \
  "ldi " a ", 0x7f"                   "\n\t" \
  "sbrc " b ", 7"                     "\n\t" \
  "ldi " a ", 0x80"                   "\n\t" \
  "1:"                                "\n\t"
#define RVB_SATSUB(a, b) \
  "sub " a ", " b                     "\n\t" \
  "brvc 1f"                           "\n\t" \
  "ldi " a ", 0x7f"                   "\n\t" \
  "sbrs " b ", 7"                     "\n\t" \
  "ldi " a ", 0x80"                   "\n\t" \
  "1:"                                "\n\t"

// r1 = a * b / 256 rounded to nearest (half up) / truncated toward zero.
#define RVB_MULRN(a, b) \
  "mulsu " a ", " b                   "\n\t" \
  "sbrc r0, 7"                        "\n\t" \
  "inc r1"                            "\n\t"
#define RVB_MULTZ(a, b) \
  "mulsu " a ", " b                   "\n\t" \
  "tst r0"                            "\n\t" \
  "breq 1f"                           "\n\t" \
  "sbrc r1, 7"                        "\n\t" \
  "inc r1"                            "\n\t" \
  "1:"                                "\n\t"

// Allpass, MI form: x += g d; line = x; x = d - g x (r18 = x, r19 = d,
// r20 = g). The inverted form has the signs of g swapped.
#define RVB_AP(p, base, len) \
  RVB_LD("r19", p, base + len) \
  RVB_MULRN("r19", "r20") \
  RVB_SATADD("r18", "r1") \
  "subi r30, " #len                   "\n\t" \
  "st Z, r18"                         "\n\t" \
  RVB_MULRN("r18", "r20") \
  RVB_SATSUB("r19", "r1") \
  "mov r18, r19"                      "\n\t"
#define RVB_AP_INV(p, base, len) \
  RVB_LD("r19", p, base + len) \
  RVB_MULRN("r19", "r20") \
  RVB_SATSUB("r18", "r1") \
  "subi r30, " #len                   "\n\t" \
  "st Z, r18"                         "\n\t" \
  RVB_MULRN("r18", "r20") \
  RVB_SATADD("r19", "r1") \
  "mov r18, r19"                      "\n\t"

// r23 = interpolated read at page p, base + offset (8.8, uint16 at address
// operand o): (a * (255 - f) + b * f) >> 8. Uses r19, r20 (g, reloaded),
// r21-r23.
#define RVB_INTERP(p, base, o) \
  "lds r30, %[" o "] + 1"             "\n\t" \
  "lds r22, %[" o "]"                 "\n\t" \
  "add r30, r26"                      "\n\t" \
  "subi r30, lo8(-(" #base "))"       "\n\t" \
  "ldi r31, hi8(bass_reverb_mem + " #p " * 256)" "\n\t" \
  "ld r19, Z"                         "\n\t" \
  "inc r30"                           "\n\t" \
  "ld r21, Z"                         "\n\t" \
  "mov r23, r22"                      "\n\t" \
  "com r23"                           "\n\t" \
  "mulsu r19, r23"                    "\n\t" \
  "mov r20, r0"                       "\n\t" \
  "mov r23, r1"                       "\n\t" \
  "mulsu r21, r22"                    "\n\t" \
  "add r20, r0"                       "\n\t" \
  "adc r23, r1"                       "\n\t" \
  "ldi r20, 160"                      "\n\t"

// Loop lowpass on r18 with state at address s: lp += round((x - lp) * klp).
#define RVB_LP(s) \
  "lds r27, " s                       "\n\t" \
  "mov r21, r18"                      "\n\t" \
  RVB_SATSUB("r21", "r27") \
  "lds r22, %[klp]"                   "\n\t" \
  RVB_MULRN("r21", "r22") \
  RVB_SATADD("r27", "r1") \
  "sts " s ", r27"                    "\n\t" \
  "mov r18, r27"                      "\n\t"
#endif  // __AVR__

class Reverb {
 public:
  static void Clear() {
    for (uint8_t p = 0; p < kReverbPages; ++p) ClearPage(p);
  }

  // One page (256 bytes) at a time, so that switching the reverb on (a
  // preset change) spreads the 2 kB clear over 8 blocks instead of
  // overrunning one.
  static void ClearPage(uint8_t page) {
    int8_t* m = bass_reverb_mem + (static_cast<uint16_t>(page) << 8);
    uint8_t i = 0;
    do {
      *m++ = 0;
    } while (++i);
    lp_1_ = lp_2_ = 0;
  }

  // rt: loop gain (0..255, truncating), klp: loop lowpass (255 = open).
  static void set_params(uint8_t rt, uint8_t klp) {
    rt_ = rt;
    klp_ = klp;
  }

  // LFOs, once per block (4 ticks): raised cosine (0..255), 0.5 Hz and
  // 0.3 Hz, scaled to MI's modulation depths: AP1 read at 1.24 + 0..7
  // samples, DEL2 tap at 48..60 samples into its last segment (MI: 4680 +
  // 0..100 of 4782).
  static void UpdateLfos() {
    lfo_1_ += 8 * kReverbTicks;
    lfo_2_ += 5 * kReverbTicks;
    o1_ = 317 + static_cast<uint16_t>(
        pgm_read_byte(shruthi::wav_res_sine + (lfo_1_ >> 8))) * 7;
    o2_ = 12300 + static_cast<uint16_t>(
        pgm_read_byte(shruthi::wav_res_sine + (lfo_2_ >> 8))) * 12;
  }

  static int8_t Tick(int8_t input) __attribute__((noinline)) {
#ifdef __AVR__
    int8_t out;
    asm volatile(
      "lds r26, %[wp]"                "\n\t"
      // Input at full level: the tank keeps the most resolution there.
      "mov r18, %[in]"                "\n\t"
      // Smear AP1: modulated read inside AP1, written back at offset 12.
      RVB_INTERP(0, 0, "o1")
      RVB_ST("r23", 0, 12)
      // Input diffusers.
      RVB_AP(0, 0, 14)
      RVB_AP(0, 15, 20)
      RVB_AP(0, 36, 30)
      RVB_AP(0, 67, 49)
      "mov r24, r18"                  "\n\t"   // apout
      // Left: apout + DEL2~ * rt -> LP -> DAP1A (inv) -> DAP1B -> DEL1.
      RVB_INTERP(0, 117, "o2")
      "lds r21, %[rt]"                "\n\t"
      RVB_MULTZ("r23", "r21")
      "mov r18, r24"                  "\n\t"
      RVB_SATADD("r18", "r1")
      RVB_LP("%[lp1]")
      RVB_AP_INV(1, 0, 203)
      RVB_AP(2, 0, 250)
      RVB_ST("r18", 5, 0)
      "mov r25, r18"                  "\n\t"   // left output
      // Right: apout + DEL1 * rt -> LP -> DAP2A -> DAP2B (inv) -> DEL2.
      RVB_LD("r19", 1, 255)                    // DEL1 tail (DEL1c)
      RVB_LD("r21", 0, 255)                    // cascade: DEL1b -> DEL1c,
      RVB_ST("r21", 1, 204)
      RVB_LD("r21", 5, 255)                    // page 5 -> DEL1b
      RVB_ST("r21", 0, 179)
      "lds r21, %[rt]"                "\n\t"
      RVB_MULTZ("r19", "r21")
      "mov r18, r24"                  "\n\t"
      RVB_SATADD("r18", "r1")
      RVB_LP("%[lp2]")
      RVB_AP(3, 0, 234)
      RVB_AP_INV(4, 0, 204)
      RVB_LD("r21", 7, 255)                    // DEL2 cascade: 7 -> DEL2c,
      RVB_ST("r21", 0, 117)
      RVB_LD("r21", 6, 255)                    // 6 -> 7,
      RVB_ST("r21", 7, 0)
      RVB_ST("r18", 6, 0)                      // then write the input.
      // out = L / 2 + R / 2 (each halved toward zero).
      "clr r1"                        "\n\t"
      "asr r25"                       "\n\t"
      "sbrc r25, 7"                   "\n\t"
      "adc r25, r1"                   "\n\t"
      "asr r18"                       "\n\t"
      "sbrc r18, 7"                   "\n\t"
      "adc r18, r1"                   "\n\t"
      "add r25, r18"                  "\n\t"
      "mov %[out], r25"               "\n\t"
      "dec r26"                       "\n\t"
      "sts %[wp], r26"                "\n\t"
      : [out] "=r" (out)
      : [in] "r" (input), [o1] "i" (&o1_), [o2] "i" (&o2_),
        [wp] "i" (&write_ptr_), [rt] "i" (&rt_), [klp] "i" (&klp_),
        [lp1] "i" (&lp_1_), [lp2] "i" (&lp_2_)
      : "r0", "r18", "r19", "r20", "r21", "r22", "r23", "r24", "r25",
        "r26", "r27", "r30", "r31", "memory"
    );
    return out;
#else
    // Host twin of the asm above (bit-exact).
    int8_t (*m)[256] = reinterpret_cast<int8_t (*)[256]>(bass_reverb_mem);
    struct Op {
      static int8_t sat(int16_t v) { return v > 127 ? 127 : (v < -128 ? -128 : v); }
      static int8_t rn(int8_t a, uint8_t b) {
        int16_t p = a * b;
        int8_t hi = static_cast<int8_t>(static_cast<uint16_t>(p) >> 8);
        return (p & 0x80) ? hi + 1 : hi;
      }
      static int8_t tz(int8_t a, uint8_t b) {
        int16_t p = a * b;
        int8_t hi = static_cast<int8_t>(static_cast<uint16_t>(p) >> 8);
        return ((p & 0xff) && hi < 0) ? hi + 1 : hi;
      }
    };
    const uint8_t w = write_ptr_, g = kReverbDiffusion;
    #define RV(p, k) m[p][static_cast<uint8_t>(w + (k))]
    const uint16_t o1 = o1_, o2 = o2_;
    #define RVB_INTERP_C(p, base, o) ({ \
      uint8_t i_ = static_cast<uint8_t>(w + (o >> 8) + (base)); \
      int8_t a_ = m[p][i_], b_ = m[p][static_cast<uint8_t>(i_ + 1)]; \
      uint8_t f_ = o & 0xff; \
      static_cast<int8_t>(static_cast<uint16_t>( \
          a_ * static_cast<uint8_t>(~f_) + b_ * f_) >> 8); })
    #define RVB_AP_C(p, base, len) { \
      int8_t d = RV(p, (base) + (len)); \
      x = Op::sat(x + Op::rn(d, g)); RV(p, base) = x; \
      x = Op::sat(d - Op::rn(x, g)); }
    #define RVB_AP_INV_C(p, base, len) { \
      int8_t d = RV(p, (base) + (len)); \
      x = Op::sat(x - Op::rn(d, g)); RV(p, base) = x; \
      x = Op::sat(d + Op::rn(x, g)); }
    #define RVB_LP_C(s) { \
      int8_t t = Op::sat(x - s); s = Op::sat(s + Op::rn(t, klp_)); x = s; }
    int8_t x = input;
    RV(0, 12) = RVB_INTERP_C(0, 0, o1);
    RVB_AP_C(0, 0, 14)
    RVB_AP_C(0, 15, 20)
    RVB_AP_C(0, 36, 30)
    RVB_AP_C(0, 67, 49)
    const int8_t apout = x;
    int8_t d2 = RVB_INTERP_C(0, 117, o2);
    x = Op::sat(apout + Op::tz(d2, rt_));
    RVB_LP_C(lp_1_)
    RVB_AP_INV_C(1, 0, 203)
    RVB_AP_C(2, 0, 250)
    RV(5, 0) = x;
    const int8_t left = x;
    int8_t d1 = RV(1, 255);
    RV(1, 204) = RV(0, 255);
    RV(0, 179) = RV(5, 255);
    x = Op::sat(apout + Op::tz(d1, rt_));
    RVB_LP_C(lp_2_)
    RVB_AP_C(3, 0, 234)
    RVB_AP_INV_C(4, 0, 204)
    RV(0, 117) = RV(7, 255);
    RV(7, 0) = RV(6, 255);
    RV(6, 0) = x;
    write_ptr_ = w - 1;
    return static_cast<int8_t>(left / 2 + x / 2);
    #undef RV
    #undef RVB_INTERP_C
    #undef RVB_AP_C
    #undef RVB_AP_INV_C
    #undef RVB_LP_C
#endif
  }

 private:
  static uint8_t write_ptr_;
  static int8_t lp_1_, lp_2_;
  static uint8_t rt_, klp_;
  static uint16_t lfo_1_, lfo_2_;
  static uint16_t o1_, o2_;
};

}  // namespace bass

#endif  // BASS_REVERB_H_
