#!/bin/sh
set -e
SRC=../firmware; FLAGS="-mmcu=atmega644p -I$SRC -Os -w -DF_CPU=20000000 -D__PROG_TYPES_COMPAT__ -fshort-enums -ffunction-sections -fdata-sections -DATMEGA644P -mcall-prologues -fno-move-loop-invariants -fno-exceptions"
avr-g++ $FLAGS -c test_osc.cc -o test_osc.o
avr-g++ $FLAGS -c $SRC/shruthi/oscillator.cc -o osc.o
avr-g++ $FLAGS -c $SRC/shruthi/resources.cc -o res.o
avr-g++ $FLAGS -c $SRC/avrlib/random.cc -o rnd.o
avr-g++ -mmcu=atmega644p -Wl,--gc-sections test_osc.o osc.o res.o rnd.o -o test.elf
ADDR=$(avr-nm test.elf | awk '/ results$/{print $1}')
./driver test.elf $(printf '%x' $((0x$ADDR - 0x800000))) 68 3000000000 > out.hex 2>/dev/null
python3 decode.py out.hex
