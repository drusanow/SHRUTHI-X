# Top-level build. Run inside the Docker image (see README) to get the exact
# avr-gcc 7.3 toolchain the CPU measurements were made with.
FW      := firmware
MAKEFW  := $(MAKE) -C $(FW) -f shruthi/makefile AVRLIB_TOOLS_PATH=
BASEDEF := -DDISABLE_DEFAULT_UART_RX_ISR -fno-toplevel-reorder
NAME    := shruthi1_YAM0.05_braids1

.PHONY: all fw fast syx web sim bench check clean size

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
