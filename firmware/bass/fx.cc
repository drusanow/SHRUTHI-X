// SHRUTHI X 1.6: chorus / flanger state and the AVR loop (see fx.h).
#include "bass/fx.h"

extern "C" {
uint16_t bass_fx_wp;
uint16_t bass_fx_ri;
uint8_t bass_fx_rf;
uint8_t bass_fx_fb;
}

#ifdef __AVR__
// Chorus / flanger loop, 40 samples (C twin: DelayFx::Mod in fx.h).
// void bass_fx_mod(const int8_t* y, uint8_t* out, int16_t advance, uint8_t h)
// y r25:24 -> X, out r23:22 -> Y, advance r21:20 -> r13:12 (sign r10),
// h r18 -> r16. Line: r25:24 read integer, r15:14 write address (absolute), r20
// read fraction, r21 feedback. Multiplier operands live in r16..r23.
asm(
  ".section .text.bass_fx_mod,\"ax\",@progbits\n"
  ".global bass_fx_mod\n"
  "bass_fx_mod:\n"
  "  push r2\n  push r3\n  push r10\n  push r11\n  push r12\n  push r13\n"
  "  push r14\n  push r15\n  push r16\n  push r17\n  push r28\n  push r29\n"
  "  movw r26, r24\n"
  "  movw r28, r22\n"
  "  movw r12, r20\n"
  "  mov r16, r18\n"
  "  clr r10\n"
  "  sbrc r13, 7\n"
  "  com r10\n"
  "  ldi r18, 40\n"
  "  mov r11, r18\n"
  "  lds r24, bass_fx_ri\n"
  "  lds r25, bass_fx_ri+1\n"
  "  lds r14, bass_fx_wp\n"
  "  lds r15, bass_fx_wp+1\n"
  "  ldi r18, hi8(bass_reverb_mem)\n"
  "  add r15, r18\n"
  "  lds r20, bass_fx_rf\n"
  "  lds r21, bass_fx_fb\n"
  "1:\n"
  // Read position += advance (8.8 over 11.8 bits).
  "  add r20, r12\n"
  "  adc r24, r13\n"
  "  adc r25, r10\n"
  "  andi r25, 7\n"
  // a = line[ri], b = line[ri + 1] (wrapping).
  "  movw r30, r24\n"
  "  subi r31, hi8(-(bass_reverb_mem))\n"
  "  ld r17, Z\n"
  "  adiw r30, 1\n"
  "  cpi r31, hi8(bass_reverb_mem + 2048)\n"
  "  brne 2f\n"
  "  subi r31, 8\n"
  "2:\n"
  "  ld r18, Z\n"
  // d = (a * ~f + b * f) >> 8.
  "  mov r19, r20\n"
  "  com r19\n"
  "  mulsu r17, r19\n"
  "  movw r2, r0\n"
  "  mulsu r18, r20\n"
  "  add r2, r0\n"
  "  adc r3, r1\n"
  "  mov r17, r3\n"
  // x; line[wp] = sat(x + d * fb >> 8).
  "  ld r22, X+\n"
  "  mulsu r17, r21\n"
  "  mov r19, r22\n"
  "  add r19, r1\n"
  "  brvc 3f\n"
  "  ldi r19, 0x7f\n"
  "  sbrc r1, 7\n"
  "  ldi r19, 0x80\n"
  "3:\n"
  "  movw r30, r14\n"
  "  st Z+, r19\n"
  "  cpi r31, hi8(bass_reverb_mem + 2048)\n"
  "  brne 4f\n"
  "  subi r31, 8\n"
  "4:\n"
  "  movw r14, r30\n"
  // out = sat(sat(x + d * h >> 8) - x * h >> 8) ^ 0x80.
  "  mulsu r17, r16\n"
  "  mov r19, r22\n"
  "  add r19, r1\n"
  "  brvc 5f\n"
  "  ldi r19, 0x7f\n"
  "  sbrc r1, 7\n"
  "  ldi r19, 0x80\n"
  "5:\n"
  "  mulsu r22, r16\n"
  "  sub r19, r1\n"
  "  brvc 6f\n"
  "  ldi r19, 0x7f\n"
  "  sbrs r1, 7\n"
  "  ldi r19, 0x80\n"
  "6:\n"
  "  subi r19, 0x80\n"
  "  st Y+, r19\n"
  "  dec r11\n"
  "  brne 1b\n"
  "  clr r1\n"
  "  sts bass_fx_ri, r24\n"
  "  sts bass_fx_ri+1, r25\n"
  "  ldi r18, hi8(bass_reverb_mem)\n"
  "  sub r15, r18\n"
  "  sts bass_fx_wp, r14\n"
  "  sts bass_fx_wp+1, r15\n"
  "  sts bass_fx_rf, r20\n"
  "  pop r29\n  pop r28\n  pop r17\n  pop r16\n  pop r15\n  pop r14\n  pop r13\n"
  "  pop r12\n  pop r11\n  pop r10\n  pop r3\n  pop r2\n"
  "  ret\n"
  ".text\n"
);
#endif
