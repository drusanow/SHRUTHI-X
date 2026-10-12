#include <avr/io.h>
#include "simavr/avr/avr_mcu_section.h"
AVR_MCU(F_CPU, "atmega644p");
AVR_MCU_SIMAVR_CONSOLE(&GPIOR0);
