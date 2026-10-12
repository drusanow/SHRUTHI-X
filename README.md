# shruthi-yam-braids

Custom firmware for the Mutable Instruments Shruthi-1 (Polivoks board). It is built on bjoeri's YAM 0.05 and adds:

- Braids-style oscillators
- a wavefolder and drive stage
- an optional cleaner fast-PWM output

The repo also includes a simulator harness and a browser emulator.

- **Just want to flash it?** Use `releases/shruthi1_YAM0.05_braids1.syx`. `docs/firmware-notes.md` covers the new modes, the FX and the install steps.
- **Try before flashing:** open `releases/shruthi-bench.html` in a browser.
- **Developing:** see `CLAUDE.md` for build steps, hard rules and hardware facts, and `docs/roadmap.md` for what's next.

## Quick start (Mac)

```sh
# Exact toolchain (avr-gcc 7.3) via Docker. Builds both firmwares and checks them against releases/
docker build -t shruthi-avr .
docker run --rm -v "$PWD":/work shruthi-avr make check
```

Outputs land in `dist/`.

## Flashing from a Mac

1. Get SysEx Librarian and set its delay between messages to 250 ms.
2. Hold the leftmost switch while powering on the Shruthi. The LEDs alternate when it is in bootloader mode.
3. Send the `.syx` file. The Shruthi restarts when the transfer finishes.

Your patches are kept when you reflash.

## History

The commits are ordered so you can see exactly what changed relative to upstream:

1. upstream baseline: YAM 0.05 with vendored avril
2. build fixes for avr-gcc 7
3. the Braids/FX/fast-PWM changes
4. tooling and docs

## Credits

Shruthi-1 and Braids are by Olivier Gillet (Mutable Instruments). YAM is by bjoeri. The project is licensed GPL-3.0.
