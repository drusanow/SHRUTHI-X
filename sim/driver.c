// Minimal simavr driver: run an ELF until it sleeps (or a cycle limit),
// then dump a RAM region given as hex address + length.
#include <stdio.h>
#include <stdlib.h>
#include "simavr/sim_avr.h"
#include "simavr/sim_elf.h"
int main(int argc, char** argv) {
  elf_firmware_t f = {0};
  if (elf_read_firmware(argv[1], &f)) { fprintf(stderr, "elf\n"); return 1; }
  avr_t* avr = avr_make_mcu_by_name("atmega644p");
  avr_init(avr);
  avr_load_firmware(avr, &f);
  avr->frequency = 20000000;
  unsigned long addr = strtoul(argv[2], 0, 16), len = strtoul(argv[3], 0, 10);
  unsigned long long limit = argc > 4 ? strtoull(argv[4], 0, 10) : 2000000000ULL;
  int state = cpu_Running;
  while (state != cpu_Done && state != cpu_Crashed && avr->cycle < limit) {
    state = avr_run(avr);
    if (avr->state == cpu_Sleeping && !avr->sreg[S_I]) break;
  }
  fprintf(stderr, "state=%d cycles=%llu pc=%04x\n", state,
          (unsigned long long)avr->cycle, avr->pc);
  for (unsigned long i = 0; i < len; ++i) printf("%02x", avr->data[addr + i]);
  printf("\n");
  return 0;
}
