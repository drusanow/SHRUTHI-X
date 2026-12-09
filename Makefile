# Top-level build. Run inside the Docker image (see README) to get the exact
# avr-gcc 7.3 toolchain the CPU measurements were made with.
FW      := firmware
MAKEFW  := $(MAKE) -C $(FW) -f shruthi/makefile AVRLIB_TOOLS_PATH=
BASEDEF := -DDISABLE_DEFAULT_UART_RX_ISR -fno-toplevel-reorder
NAME    := shruthi1_YAM0.05_braids1

.PHONY: all fw fast syx web sim bench check clean size bass bass-prof web-bass host wasm bass-twins bass-bitexact

all: syx

fw:
	$(MAKEFW) -j8
	mkdir -p dist && cp $(FW)/build/shruthi1/shruthi1.hex dist/$(NAME).hex && cp $(FW)/build/shruthi1/shruthi1.elf dist/$(NAME).elf

fast:
	$(MAKEFW) -j8 BUILD_ROOT=build-fast/ EXTRA_DEFINES="$(BASEDEF) -DFAST_PWM_CARRIER"
	mkdir -p dist && cp $(FW)/build-fast/shruthi1/shruthi1.hex dist/$(NAME)_fastpwm.hex && cp $(FW)/build-fast/shruthi1/shruthi1.elf dist/$(NAME)_fastpwm.elf

syx: fw fast
	python3 tools/hex2syx.py dist/$(NAME).hex dist/$(NAME).syx
	python3 tools/hex2syx.py dist/$(NAME)_fastpwm.hex dist/$(NAME)_fastpwm.syx

size: fw
	avr-size $(FW)/build/shruthi1/shruthi1.elf
	@echo "flash limit: 64512 (bootloader at 0xFC00)"

# Must stay byte-identical to releases/ unless firmware source changed on purpose.
check: syx
	cmp dist/$(NAME).hex releases/$(NAME).hex && cmp dist/$(NAME)_fastpwm.hex releases/$(NAME)_fastpwm.hex && echo "dist matches releases"

# Shruthi BASS firmware (firmware/bass/, see docs/bass-synth-spec.md).
bass:
	$(MAKE) -C $(FW) -f bass/makefile AVRLIB_TOOLS_PATH= -j8
	mkdir -p dist && cp $(FW)/build/bass/bass.hex dist/shruthi1_bass.hex && cp $(FW)/build/bass/bass.elf dist/shruthi1_bass.elf
	python3 tools/hex2syx.py dist/shruthi1_bass.hex dist/shruthi1_bass.syx
	avr-size $(FW)/build/bass/bass.elf

# CPU table for the bass firmware (worst block incl. ISR; budget 20480).
bass-prof: bass sim
	cd sim && for s in scenarios/bass/t_*.txt; do printf "%-28s " $$s; bash prof.sh ../dist/shruthi1_bass.elf $$s 1.5 2>&1 | head -1 | grep -o "pb_max=[0-9]* budget=[0-9]* glitches=[0-9]*"; done

# Host / WebAssembly build of the bass engine (same source, C twins for the
# AVR asm; see host/). `wasm` needs clang + wasm-ld.
host:
	$(MAKE) -C host native
wasm:
	$(MAKE) -C host wasm

# Asm routines vs their C twins, and the whole firmware vs the host build.
bass-twins: sim
	bash host/test/twins.sh
bass-bitexact: bass sim host
	for s in saw1 tail t_saw3_rfx t_wt3x_rfx_hi t_morph3_top t_sync_r_top t_mod_wt wtchk_2_64_48 t_wt3x_cho_hi t_wt3x_flg_top t_wt3x_ech_hi; do bash host/bitexact.sh sim/scenarios/bass/$$s.txt || exit 1; done

# Real-time browser page for the bass firmware (engine = bass_engine.wasm).
web-bass: bass wasm
	cp dist/shruthi1_bass.hex web/fw_bass.hex
	cd web && python3 assemble_bass.py

sim:
	$(MAKE) -C sim

bench: sim
	cd sim && sh bench.sh

web: syx
	cp dist/$(NAME).hex web/fw_main.hex
	cp dist/$(NAME)_fastpwm.hex web/fw_new.hex
	cd web && python3 assemble.py

clean:
	rm -rf $(FW)/build $(FW)/build-fast dist
	$(MAKE) -C sim clean
