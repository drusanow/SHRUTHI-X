# SHRUTHI X firmware (formerly Shruthi BASS). Build from firmware/:  make -f bass/makefile
VERSION        = 1.5
MCU_NAME       = 644
TARGET         = bass
PACKAGES       = avrlib bass
RESOURCES      = shruthi/resources
EXTRA_DEFINES  = -mrelax -DDISABLE_DEFAULT_UART_RX_ISR -fno-toplevel-reorder -DBASS_BUILD
# Fixed RAM map: page-aligned buffers at the bottom of SRAM, .data/.bss after
# them (no alignment gaps). 0x100 reverb (8 pages), 0x900 shaper (2 pages),
# 0xB00 audio ring (120 B, 128-aligned), 0xB80 MIDI ring (32 B), 0xBA0 .data.
EXTRA_LD_FLAGS = ,--relax,--defsym=bass_reverb_mem=0x800100,--defsym=bass_shaper=0x800900,--defsym=bass_audio_buf=0x800B00,--defsym=bass_midi_buf=0x800B80,-Tdata=0x800BA0

LOCK           = 2f
LFUSE          = ff
HFUSE          = d6
EFUSE          = fd

include avrlib/makefile.mk

include $(DEP_FILE)
