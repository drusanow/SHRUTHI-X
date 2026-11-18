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
#include "simavr/avr_twi.h"
#include "simavr/avr_ioport.h"

// HD44780 model on PORTC (RS = C2, E = C3, data = C4-C7, 4-bit mode):
// LCDSIM=1 prints the final DDRAM (codes 8-15 as digits 0-7... see below)
// and CGRAM, decoded from the actual pin activity.
static struct {
  avr_t* avr; int mode8, phase, cgram_mode; uint8_t hi, addr, cgaddr;
  uint8_t ddram[128]; uint8_t cgram[64]; unsigned writes;
} lcd = { 0, 1 };
static void lcd_e_hook(struct avr_irq_t* irq, uint32_t value, void* param) {
  if (value) return;  // act on the falling edge of E
  uint8_t port = lcd.avr->data[0x28];
  uint8_t nib = port >> 4, rs = (port >> 2) & 1;
  if (lcd.mode8) { if (!rs && nib == 0x2) { lcd.mode8 = 0; lcd.phase = 0; } return; }
  if (!lcd.phase) { lcd.hi = nib; lcd.phase = 1; return; }
  lcd.phase = 0;
  uint8_t b = (lcd.hi << 4) | nib;
  if (!rs) {
    if (b & 0x80) { lcd.addr = b & 0x7f; lcd.cgram_mode = 0; }
    else if (b & 0x40) { lcd.cgaddr = b & 0x3f; lcd.cgram_mode = 1; }
    else if (b == 0x01) { memset(lcd.ddram, ' ', sizeof lcd.ddram); lcd.addr = 0; lcd.cgram_mode = 0; }
    else if (b == 0x02) { lcd.addr = 0; lcd.cgram_mode = 0; }
  } else {
    ++lcd.writes;
    if (lcd.cgram_mode) { lcd.cgram[lcd.cgaddr] = b; lcd.cgaddr = (lcd.cgaddr + 1) & 63; }
    else { lcd.ddram[lcd.addr & 0x7f] = b; lcd.addr = (lcd.addr + 1) & 0x7f; }
  }
}

// EXT=<8 KB file>: a 24LC64 on the TWI (address 0x50, 16-bit addresses,
// 32-byte pages, no acknowledge for 5 ms after a write), loaded from the
// file and written back to EXTOUT (if set) at the end.
static struct {
  avr_t* avr; avr_irq_t* irq; uint8_t ee[8192];
  int selected, index, wrote; uint16_t reg; unsigned long long busy_until;
  unsigned writes, nacks;
} ext;
static void ext_hook(struct avr_irq_t* irq, uint32_t value, void* param) {
  avr_twi_msg_irq_t v; v.u.v = value;
  if (v.u.twi.msg & TWI_COND_STOP) {
    if (ext.selected && ext.wrote) ext.busy_until = ext.avr->cycle + 100000ULL;  // 5 ms
    ext.selected = 0; ext.index = 0; ext.wrote = 0;
  }
  if (v.u.twi.msg & TWI_COND_START) {
    ext.selected = 0; ext.index = 0;
    if ((v.u.twi.addr & 0xfe) == 0xa0) {
      if (ext.avr->cycle < ext.busy_until) { ++ext.nacks; return; }
      ext.selected = v.u.twi.addr;
      avr_raise_irq(ext.irq + TWI_IRQ_INPUT, avr_twi_irq_msg(TWI_COND_ACK, ext.selected, 1));
    }
  }
  if (!ext.selected) return;
  if (v.u.twi.msg & TWI_COND_WRITE) {
    avr_raise_irq(ext.irq + TWI_IRQ_INPUT, avr_twi_irq_msg(TWI_COND_ACK, ext.selected, 1));
    if (ext.index < 2) {
      ext.reg = (ext.reg << 8) | v.u.twi.data;
      if (ext.index == 1) ext.reg &= 8191;
    } else {
      // Page write: the address wraps within the 32-byte page.
      ext.ee[ext.reg] = v.u.twi.data; ++ext.writes; ext.wrote = 1;
      ext.reg = (ext.reg & ~31) | ((ext.reg + 1) & 31);
    }
    ext.index++;
  }
  if (v.u.twi.msg & TWI_COND_READ) {
    uint8_t d = ext.ee[ext.reg]; ext.reg = (ext.reg + 1) & 8191;
    avr_raise_irq(ext.irq + TWI_IRQ_INPUT, avr_twi_irq_msg(TWI_COND_READ, ext.selected, d));
    ext.index++;
  }
}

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
  if (getenv("LCDSIM")) {
    lcd.avr = avr; memset(lcd.ddram, ' ', sizeof lcd.ddram);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('C'), 3), lcd_e_hook, NULL);
  }
  if (getenv("EXT")) {
    FILE* ef = fopen(getenv("EXT"), "rb");
    memset(ext.ee, 0xff, sizeof ext.ee);
    if (ef) { fread(ext.ee, 1, sizeof ext.ee, ef); fclose(ef); }
    ext.avr = avr;
    static const char* names[2] = { "ext.out", "ext.in" };
    ext.irq = avr_alloc_irq(&avr->irq_pool, 0, 2, names);
    avr_irq_register_notify(ext.irq + TWI_IRQ_OUTPUT, ext_hook, NULL);
    avr_connect_irq(ext.irq + TWI_IRQ_INPUT, avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_INPUT));
    avr_connect_irq(avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_OUTPUT), ext.irq + TWI_IRQ_OUTPUT);
  }
  // POKES="ms:addr=val,addr=val,..." (hex addresses and values) at ms.
  unsigned long long pokes_at = 0; char pokes[512] = "";
  if (getenv("POKES")) { pokes_at = strtoull(getenv("POKES"), 0, 10) * 20000ULL; snprintf(pokes, sizeof pokes, "%s", strchr(getenv("POKES"), ':') + 1); }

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
  unsigned long long measure_from = 0, first_settle = ~0ULL;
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
      if (bi == ev[ei].n) { bi = 0; ++ei; if (ei == nev) { measure_from = avr->cycle + 20000000ULL / 10; if (first_settle != ~0ULL && measure_from < first_settle) measure_from = first_settle; } }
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
    if (pokes_at && avr->cycle >= pokes_at) {
      pokes_at = 0;
      for (char* q = pokes; q && *q; ) {
        unsigned a, v; if (sscanf(q, "%x=%x", &a, &v) == 2) avr->data[a] = v;
        q = strchr(q, ','); if (q) ++q;
      }
    }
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
    if (!inside && avr->pc == pb) {
      if (!pb_total) {
        fprintf(stderr, "first block at %.1f ms\n", avr->cycle / 20000.0);
        // Measure from 0.3 s after the audio starts at the earliest (the
        // ring starts empty; a long power-on must not count as glitches).
        unsigned long long settle = avr->cycle + 6000000ULL;
        if (measure_from && measure_from < settle) measure_from = settle;
        first_settle = settle;
      }
      ++pb_total; inside = 1; in_pb = avr->cycle; sp_entry = sp; }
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
  if (getenv("LCDSIM")) {
    // DDRAM rows (0x00 and 0x40), then each referenced custom character.
    for (int r = 0; r < 2; ++r) {
      fprintf(stderr, "LCDSIM|");
      for (int c = 0; c < 16; ++c) { uint8_t ch = lcd.ddram[r * 64 + c]; fputc(ch < 16 ? '0' + (ch & 7) : ch == 0xff ? '#' : (ch >= 32 && ch < 127 ? ch : '?'), stderr); }
      fprintf(stderr, "|\n");
    }
    fprintf(stderr, "CGRAM");
    for (int i = 0; i < 64; ++i) fprintf(stderr, " %02x", lcd.cgram[i]);
    fprintf(stderr, "\nLCD writes %u\n", lcd.writes);
  }
  if (getenv("EXT")) {
    fprintf(stderr, "EXT writes=%u busy_nacks=%u\n", ext.writes, ext.nacks);
    if (getenv("EXTOUT")) { FILE* ef = fopen(getenv("EXTOUT"), "wb"); fwrite(ext.ee, 1, sizeof ext.ee, ef); fclose(ef); }
  }
  if (getenv("DUMP")) { unsigned da = strtoul(getenv("DUMP"), 0, 16); int dn = getenv("DUMPN") ? atoi(getenv("DUMPN")) : 40; fprintf(stderr, "DUMP"); for (int i = 0; i < dn; ++i) fprintf(stderr, " %02x", avr->data[da + i]); fprintf(stderr, "\n"); }
  if (getenv("LCD")) { unsigned la = strtoul(getenv("LCD"), 0, 16); fprintf(stderr, "LCD|"); for (int i = 0; i < 32; ++i) { unsigned char ch = avr->data[la + i]; fputc(ch >= 32 && ch < 127 ? ch : '.', stderr); if (i == 15) fprintf(stderr, "|\nLCD|"); } fprintf(stderr, "|\n"); }
  printf("min_sp=%04x pb_total=%llu final_pc=%04x ", min_sp, pb_total, avr->pc); printf("sim_ms=%.0f events_sent=%d/%d blocks=%llu pb_avg=%llu pb_max=%llu budget=20480 glitches=%u\n",
         avr->cycle / 20000.0, ei, nev, pb_n, pb_n ? pb_sum / pb_n : 0, pb_max, glitches);
  return 0;
}
