// Runs the real Shruthi firmware in simavr, feeds MIDI on UART0, and measures:
//  - audio buffer underruns (AudioOutput::num_glitches_ increments)
//  - duration (cycles, ISRs included) of each Part::ProcessBlock call
// Usage: fw_driver fw.elf <ProcessBlock addr hex> <glitch var addr hex> <midi file> <sim seconds>
// midi file: lines "t_ms b1 b2 b3..." (hex bytes) sent at t_ms.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "simavr/sim_avr.h"
#include "simavr/sim_elf.h"
#include "simavr/avr_uart.h"
#include "simavr/sim_irq.h"
#include "simavr/sim_interrupts.h"
#include "simavr/sim_io.h"

typedef struct { unsigned long t; int n; unsigned char b[64]; } Ev;

// simavr 1.6 completes every SPI byte after a fixed ~100us (2000 cycles),
// whereas the real chip at fosc/4 takes 8 x 4 = 32 cycles. That inflated the
// cost of the LED/switch shift-register writes ~60x. Unless SLOWSPI is set,
// watch SPDR writes (chained after simavr's own handler) and raise SPIF after
// 32 cycles.
static unsigned long long spi_done_at = 0;
static void spdr_write(struct avr_t* avr, avr_io_addr_t addr, uint8_t v, void* param) {
  spi_done_at = avr->cycle + 32;
}
int main(int argc, char** argv) {
  elf_firmware_t f; memset(&f, 0, sizeof f);
  if (elf_read_firmware(argv[1], &f)) { fprintf(stderr, "elf\n"); return 1; }
  avr_t* avr = avr_make_mcu_by_name("atmega644p");
  avr_init(avr);
  avr_load_firmware(avr, &f);
  avr->frequency = 20000000;
  avr->log = 0;
  // Disable stdio echo of UART output.
  uint32_t flags = 0;
  avr_ioctl(avr, AVR_IOCTL_UART_GET_FLAGS('0'), &flags);
  flags &= ~AVR_UART_FLAG_STDIO;
  avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
  avr_irq_t* rx = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
  if (!getenv("SLOWSPI")) avr_register_io_write(avr, 0x4e, spdr_write, NULL);

  unsigned pb = strtoul(argv[2], 0, 16) / 2;   // word address -> pc is byte addr in simavr
  pb = strtoul(argv[2], 0, 16);
  unsigned gaddr = strtoul(argv[3], 0, 16);
  double secs = atof(argv[5]);
  Ev ev[512]; int nev = 0;
  FILE* mf = fopen(argv[4], "r"); char line[512];
  while (mf && fgets(line, sizeof line, mf) && nev < 512) {
    char* p = line; Ev* e = &ev[nev]; e->n = 0;
    e->t = strtoul(p, &p, 10);
    while (*p) { while (*p == ' ') ++p; if (*p == '\n' || !*p) break;
      e->b[e->n++] = strtoul(p, &p, 16); }
    if (e->n) ++nev;
  }
  unsigned long long end = (unsigned long long)(secs * 20e6);
  // simavr does not emit overflow interrupts for the 8/16-bit timers in
  // phase-correct PWM mode, so emulate them: 39.0625kHz = every 512 cycles.
  avr_int_vector_t *t2ovf = 0, *t1ovf = 0;
  for (int i = 0; i < avr->interrupts.vector_count; ++i) {
    if (avr->interrupts.vector[i]->vector == 11) t2ovf = avr->interrupts.vector[i];
    if (avr->interrupts.vector[i]->vector == 15) t1ovf = avr->interrupts.vector[i];
  }
  fprintf(stderr, "vectors t2=%p t1=%p\n", (void*)t2ovf, (void*)t1ovf);
  unsigned long long next_tick = 512, next_t1 = 0;
  static unsigned long long histbuf[32768];
  unsigned long long* hist = getenv("HIST") ? histbuf : 0;
  unsigned prev_pc = 0; unsigned long long prev_cycle = 0;
  FILE* wav = getenv("RAW") ? fopen(getenv("RAW"), "wb") : 0;
  unsigned poke_addr = 0, poke_val = 0;
  if (getenv("POKE")) sscanf(getenv("POKE"), "%x=%x", &poke_addr, &poke_val);
  uint16_t min_sp = 0xffff;
  int ei = 0, bi = 0; unsigned long long next_byte = 0;
  unsigned long long in_pb = 0; uint16_t sp_entry = 0; int inside = 0;
  unsigned long long pb_total = 0, pb_max = 0, pb_sum = 0, pb_n = 0;
  unsigned long long measure_from = 0;
  unsigned glitches = 0; uint8_t last_g = avr->data[gaddr];
  unsigned long long last_glitch_cycle = 0;
  // TRACE=<file>: log every Engine::ProcessBlock entry ("B") and every MIDI
  // byte the main loop consumes ("M xx"), so the host build can replay the
  // exact same block/byte schedule (host/native_main.cc --trace).
  FILE* trace = getenv("TRACE") ? fopen(getenv("TRACE"), "w") : 0;
  unsigned trace_pb = getenv("TRACE_PB") ? strtoul(getenv("TRACE_PB"), 0, 16) >> 1 : 0;
  unsigned trace_rd = getenv("TRACE_RD") ? strtoul(getenv("TRACE_RD"), 0, 16) : 0;
  unsigned trace_buf = getenv("TRACE_BUF") ? strtoul(getenv("TRACE_BUF"), 0, 16) : 0;
  unsigned trace_shed = getenv("TRACE_SHED") ? strtoul(getenv("TRACE_SHED"), 0, 16) : 0;
  uint8_t trace_last_rd = 0;
  while (avr->cycle < end) {
    // Feed MIDI bytes, paced at the 31250 baud byte time.
    if (ei < nev && avr->cycle >= ev[ei].t * 20000ULL && avr->cycle >= next_byte) {
      avr_raise_irq(rx, ev[ei].b[bi++]);
      next_byte = avr->cycle + 6400;
      if (bi == ev[ei].n) { bi = 0; ++ei; if (ei == nev) measure_from = avr->cycle + 20000000ULL / 10; }
    }
    if (avr->cycle >= next_tick) {
      next_tick += 512;
      if ((avr->data[0x70] & 1) && t2ovf) avr_raise_interrupt(avr, t2ovf);
      if (wav && (getenv("RAWALL") || (measure_from && avr->cycle > measure_from))) fputc(avr->data[0x8a], wav);
      if ((avr->data[0x6f] & 1) && t1ovf) {
        if (!next_t1) next_t1 = avr->cycle + 512;
      }
    }
    if (next_t1 && avr->cycle >= next_t1) { next_t1 = 0; if (avr->data[0x6f] & 1) avr_raise_interrupt(avr, t1ovf); }
    if (poke_addr && avr->cycle >= 30000000ULL) { avr->data[poke_addr] = poke_val; poke_addr = 0; }
    if (spi_done_at && avr->cycle >= spi_done_at) { avr->data[0x4d] |= 0x80; spi_done_at = 0; }
    int st = avr_run(avr);
    if (st == cpu_Done || st == cpu_Crashed) { fprintf(stderr, "cpu stopped state=%d pc=%04x\n", st, avr->pc); break; }
    uint16_t sp = avr->data[0x5d] | (avr->data[0x5e] << 8);
    if (trace) {
      if (avr->pc == trace_pb * 2) fputs(trace_shed && avr->data[trace_shed] ? "BS\n" : "B\n", trace);
      uint8_t r = avr->data[trace_rd];
      while (trace_last_rd != r) { fprintf(trace, "M %02x\n", avr->data[trace_buf + trace_last_rd]); trace_last_rd = (trace_last_rd + 1) & 31; }
    }
    if (avr->cycle > 1000000ULL && sp < min_sp) min_sp = sp;
    if (!inside && avr->pc == pb) { ++pb_total; inside = 1; in_pb = avr->cycle; sp_entry = sp; }
    else if (inside && sp > sp_entry) {
      inside = 0;
      if (getenv("DBG") && avr->cycle > 30000000ULL) fprintf(stderr, "D %llu sp=%x\n", avr->cycle - in_pb, sp_entry);
      if (measure_from && avr->cycle > measure_from) {
        unsigned long long d = avr->cycle - in_pb;
        if (d > 2000) {
        if (d > pb_max) pb_max = d; pb_sum += d; ++pb_n; }
      }
    }
    if (hist && (getenv("HISTALL") || (measure_from && avr->cycle > measure_from))) hist[prev_pc >> 1] += avr->cycle - prev_cycle;
    prev_pc = avr->pc; prev_cycle = avr->cycle;
    uint8_t g = avr->data[gaddr];
    if (g != last_g) {
      if (g > last_g && measure_from && avr->cycle > measure_from) glitches += g - last_g;
      last_g = g;
    }
  }
  if (hist) for (int i = 0; i < 32768; ++i) if (hist[i]) fprintf(stderr, "PC %04x %llu\n", i * 2, hist[i]);
  if (getenv("DUMP")) { unsigned da = strtoul(getenv("DUMP"), 0, 16); fprintf(stderr, "DUMP"); for (int i = 0; i < 40; ++i) fprintf(stderr, " %02x", avr->data[da + i]); fprintf(stderr, "\n"); }
  if (getenv("LCD")) { unsigned la = strtoul(getenv("LCD"), 0, 16); fprintf(stderr, "LCD|"); for (int i = 0; i < 32; ++i) { unsigned char ch = avr->data[la + i]; fputc(ch >= 32 && ch < 127 ? ch : '.', stderr); if (i == 15) fprintf(stderr, "|\nLCD|"); } fprintf(stderr, "|\n"); }
  printf("min_sp=%04x pb_total=%llu final_pc=%04x ", min_sp, pb_total, avr->pc); printf("sim_ms=%.0f events_sent=%d/%d blocks=%llu pb_avg=%llu pb_max=%llu budget=20480 glitches=%u\n",
         avr->cycle / 20000.0, ei, nev, pb_n, pb_n ? pb_sum / pb_n : 0, pb_max, glitches);
  return 0;
}
