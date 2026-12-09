#!/bin/bash
# Twin tests: each hand-written AVR asm routine against its C twin (the code
# the host/wasm build runs). Same source, built for the AVR (run in simavr,
# RAM dumped) and for the host; the bytes must be identical.
#   bash host/test/twins.sh     (from the repo root, after `make sim`)
set -e
cd "$(dirname "$0")"
FW=../../firmware
AF="-mmcu=atmega644p -Os -w -DF_CPU=20000000 -D__PROG_TYPES_COMPAT__ -fdata-sections -ffunction-sections \
 -fshort-enums -fno-move-loop-invariants -DDISABLE_DEFAULT_UART_RX_ISR -fno-toplevel-reorder -DBASS_BUILD \
 -DATMEGA644P -DSERIAL_RX_0 -mcall-prologues -fno-exceptions -Wl,--gc-sections"
SHARED="$FW/bass/fx.cc $FW/bass/wavetables.cc $FW/bass/presets.cc $FW/shruthi/oscillator.cc $FW/shruthi/note_stack.cc $FW/shruthi/resources.cc $FW/avrlib/random.cc"
fail=0
for t in twin_reverb twin_engine twin_fx; do
  extra="$FW/shruthi/resources.cc"; [ $t = twin_engine ] && extra="$SHARED"; [ $t = twin_fx ] && extra="$FW/bass/fx.cc"
  avr-g++ $AF -I$FW -o $t.elf $t.cc $extra
  g++ -DBASS_BUILD -I ../shim -I $FW -O2 -fwrapv -w -o $t.host $t.cc $extra
  addr=$(avr-nm $t.elf | awk '/ result$/{print $1}' | sed 's/^0080//')
  len=$((16#$(avr-nm -S $t.elf | awk '/ result$/{print $2}')))
  ../../sim/driver $t.elf $addr $len 2>/dev/null | tail -1 > $t.avr.txt
  ./$t.host > $t.host.txt
  if cmp -s $t.avr.txt $t.host.txt; then echo "$t: identical ($len bytes)"; else echo "$t: DIFFERENT"; fail=1; fi
done
exit $fail
