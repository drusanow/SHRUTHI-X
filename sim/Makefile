# Host-side simavr drivers (need libsimavr-dev + libelf-dev, or the Docker image).
CFLAGS ?= -O2
all: driver fw_driver
driver: driver.c ; $(CC) $(CFLAGS) -Iinc $< -lsimavr -lelf -lm -o $@
fw_driver: fw_driver.c ; $(CC) $(CFLAGS) -Iinc $< -lsimavr -lelf -lm -o $@
clean: ; rm -f driver fw_driver *.o *.elf out.hex pcs.txt cap.raw
