# Shruthi BASS firmware. Build from firmware/:  make -f bass/makefile
VERSION        = 0.1
MCU_NAME       = 644
TARGET         = bass
PACKAGES       = avrlib bass
RESOURCES      = shruthi/resources
EXTRA_DEFINES  = -DDISABLE_DEFAULT_UART_RX_ISR -fno-toplevel-reorder -DBASS_BUILD

LOCK           = 2f
LFUSE          = ff
HFUSE          = d6
EFUSE          = fd

include avrlib/makefile.mk

include $(DEP_FILE)
