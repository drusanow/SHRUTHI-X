# Exact toolchain used to build and measure this firmware:
# avr-gcc 7.3.0 (Atmel 3.7.0), avr-libc 2.0.0, simavr 1.6.
FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      gcc-avr avr-libc binutils-avr simavr libsimavr-dev libelf-dev gcc make python3 ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
