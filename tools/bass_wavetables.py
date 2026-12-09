#!/usr/bin/env python3
"""Generate the SHRUTHI X wavetables (firmware/bass/wavetables.{h,cc}).

Each table has 16 frames stored at 3 mip levels band-limited to 64 / 21 / 7
harmonics, with 128 / 64 / 32 samples per frame (+1 guard sample for
interpolation): enough for exact band-limiting of each mip, and 41% less
flash than 128 samples everywhere. The oscillator
picks the mip from the note so nothing aliases up to ~A7:
  mip 0 (64 harmonics): notes < 64   (f <= 330 Hz: 64 * 330 = 21 kHz, at the
                                       edge of Nyquist; the top partials are tiny)
  mip 1 (21 harmonics): notes 64..79  (f <= 784 Hz: 21 * 784 = 16.5 kHz)
  mip 2 (7 harmonics):  notes >= 80   (fine up to ~2.8 kHz fundamentals)

Frames are designed as waveforms or spectra at high resolution; the FFT is
truncated per mip and resynthesized at 128 samples, so band-limiting is
exact. All mips of a frame share one gain (from mip 0) so loudness doesn't
jump between pitch zones. Usage: python3 tools/bass_wavetables.py
"""
import os
import numpy as np

N = 2048          # design resolution
SIZES = (128, 64, 32)  # stored samples per frame, per mip
FRAMES = 16
MIPS = (64, 21, 7)
OUT_DIR = os.path.join(os.path.dirname(__file__), '..', 'firmware', 'bass')

t = np.arange(N) / N  # phase 0..1


def saw():
    return 1.0 - 2.0 * t


def pulse(width):
    return np.where(t < width, 1.0, -1.0)


def from_partials(amps, phases=None):
    x = np.zeros(N)
    for n, a in enumerate(amps, start=1):
        if a:
            ph = 0.0 if phases is None else phases[n - 1]
            x += a * np.sin(2 * np.pi * n * t + ph)
    return x


# ---- table designs ---------------------------------------------------------

def table_analog():
    frames = []
    # 0..5: saw -> square
    for k in range(6):
        a = k / 5.0
        frames.append((1 - a) * saw() + a * pulse(0.5))
    # 6..15: pulse width 50% -> 6%
    for k in range(10):
        w = 0.5 - 0.44 * (k + 1) / 10.0
        frames.append(pulse(w))
    return frames


def table_harmonic():
    counts = [1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64]
    frames = []
    for k, c in enumerate(counts):
        amps = np.zeros(64)
        n = np.arange(1, c + 1)
        # Brighter as it goes: 1/n slope, odd partials emphasised in the
        # middle frames for a hollow, organ-like stretch.
        a = 1.0 / n
        if 4 <= k <= 10:
            a = a * np.where(n % 2 == 1, 1.0, 0.45)
        amps[:c] = a
        frames.append(from_partials(amps))
    return frames


VOWELS = {  # formant frequencies (Hz) and gains (dB), male voice
    'a': ((730, 0), (1090, -6), (2440, -18)),
    'e': ((530, 0), (1840, -10), (2480, -16)),
    'i': ((270, 0), (2290, -14), (3010, -18)),
    'o': ((570, 0), (840, -4), (2410, -24)),
    'u': ((300, 0), (870, -8), (2240, -26)),
}


def vowel_spectrum(name, f0=110.0, bw=90.0):
    n = np.arange(1, 65)
    f = n * f0
    env = np.zeros(64)
    for fc, g in VOWELS[name]:
        env += 10 ** (g / 20.0) / (1 + ((f - fc) / bw) ** 2)
    return env / n ** 0.3


def table_vocal():
    order = ['a', 'e', 'i', 'o', 'u', 'a']
    frames = []
    for k in range(FRAMES):
        x = k / (FRAMES - 1) * (len(order) - 1)
        i = min(int(x), len(order) - 2)
        a = x - i
        s = (1 - a) * vowel_spectrum(order[i]) + a * vowel_spectrum(order[i + 1])
        frames.append(from_partials(s))
    return frames


def table_metal():
    frames = []
    for k in range(FRAMES):
        if k < 8:
            ratio, index = 2, 0.5 + k * 0.8
        else:
            ratio, index = 7, 0.4 + (k - 8) * 0.7
        mod = np.sin(2 * np.pi * ratio * t)
        frames.append(np.sin(2 * np.pi * t + index * mod))
    return frames


def table_fold():
    frames = []
    for k in range(FRAMES):
        g = 1.0 + k * 0.75
        s = np.sin(2 * np.pi * t) + 0.15 * k / 15.0 * np.sin(4 * np.pi * t)
        frames.append(np.sin(np.pi / 2 * g * s))
    return frames


def table_sync():
    # Hard-sync sweep: a saw slave restarted by the master every cycle, the
    # slave/master ratio rising exponentially from 1 to 6.5. The sync-lead
    # scream when scanned by an envelope.
    frames = []
    for k in range(FRAMES):
        r = 6.5 ** (k / (FRAMES - 1))
        slave = (r * t) % 1.0
        # A short fade at the reset tames the click of the restart a little.
        x = 1.0 - 2.0 * slave
        fade = np.clip(t * N / 24.0, 0, 1) * np.clip((1 - t) * N / 24.0, 0, 1)
        frames.append(x * (0.35 + 0.65 * fade))
    return frames


def table_reso():
    # Saw through a resonant 2-pole low-pass, cutoff sweeping from the 2nd
    # to the 40th harmonic (TB/CZ-style resonant lead).
    n = np.arange(1, 65)
    frames = []
    for k in range(FRAMES):
        fc = 2.0 * (20.0 ** (k / (FRAMES - 1)))
        q = 5.0
        w = n / fc
        h = 1.0 / np.sqrt((1 - w ** 2) ** 2 + (w / q) ** 2)
        frames.append(from_partials((1.0 / n) * h))
    return frames


def table_strings():
    # Ensemble / string pad: from a soft, flute-like tone to a bright bowed
    # string, with two fixed body resonances (formants) so the brighter
    # frames keep a woody character instead of a raw saw.
    n = np.arange(1, 65)
    f0 = 196.0
    body = (1.0 + 1.4 / (1 + ((n * f0 - 520.0) / 160.0) ** 2) +
            1.0 / (1 + ((n * f0 - 2700.0) / 700.0) ** 2))
    frames = []
    for k in range(FRAMES):
        a = k / (FRAMES - 1)
        slope = 2.2 - 1.3 * a          # 1/n^2.2 (soft) .. 1/n^0.9 (bright)
        amps = body / n ** slope
        # gentle odd/even balance change for movement across the scan
        amps = amps * np.where(n % 2 == 0, 0.7 + 0.3 * a, 1.0)
        frames.append(from_partials(amps))
    return frames


def table_glass():
    # Glassy, bell-like pad: sparse upper partials (squares and near-squares
    # of the fundamental, like a struck bar) whose balance climbs across the
    # scan over a steady fundamental.
    partials = [1, 3, 4, 7, 9, 12, 16, 20, 25, 31, 36, 42, 49, 56]
    frames = []
    for k in range(FRAMES):
        a = k / (FRAMES - 1)
        amps = np.zeros(64)
        amps[0] = 1.0
        for j, p in enumerate(partials[1:], start=1):
            centre = 1 + a * (len(partials) - 2)
            amps[p - 1] = 0.75 * np.exp(-((j - centre) / 2.2) ** 2) / (1 + 0.04 * j)
        frames.append(from_partials(amps))
    return frames


def table_digital():
    # PPG-ish: stepped/bit-reduced waves and sparse random spectra, phase
    # coherent so neighbouring frames crossfade without cancelling.
    rng = np.random.default_rng(1983)
    frames = []
    for k in range(FRAMES):
        if k < 6:
            # sine quantized to fewer and fewer levels
            levels = [32, 12, 6, 4, 3, 2][k]
            x = np.round(np.sin(2 * np.pi * t) * (levels / 2)) / (levels / 2)
        elif k < 11:
            # saw with sample-and-hold "decimation"
            steps = [24, 16, 10, 7, 5][k - 6]
            x = saw()[(np.floor(t * steps) / steps * N).astype(int)]
        else:
            amps = np.zeros(64)
            picks = rng.choice(np.arange(2, 40), size=4 + (k - 11) * 2, replace=False)
            amps[0] = 1.0
            amps[picks - 1] = rng.uniform(0.3, 1.0, size=len(picks))
            x = from_partials(amps)
        frames.append(x)
    return frames


TABLES = [
    ('analog', table_analog),
    ('harmonic', table_harmonic),
    ('vocal', table_vocal),
    ('metal', table_metal),
    ('fold', table_fold),
    # SHRUTHI X 1.0: leads and pads
    ('sync', table_sync),
    ('reso', table_reso),
    ('strings', table_strings),
    # 1.6: 'digital' and 'glass' removed to make room for the chorus,
    # flanger and echo (their generators stay above).
]

# ---- band-limiting and quantization ----------------------------------------


def band_limit(x, harmonics, size):
    spec = np.fft.rfft(x)
    spec[0] = 0  # no DC
    spec[harmonics + 1:] = 0
    # Resynthesize at `size` samples (exact for harmonics < size / 2).
    small = np.zeros(size // 2 + 1, dtype=complex)
    small[:harmonics + 1] = spec[:harmonics + 1]
    return np.fft.irfft(small, size) * (size / N)


def quantize(x):
    return np.clip(np.round(127.5 + x * 127.0), 0, 255).astype(int)


def build():
    data = []  # [table][mip][frame] -> 129 bytes
    for name, fn in TABLES:
        frames = fn()
        assert len(frames) == FRAMES, name
        mips = [[None] * FRAMES for _ in MIPS]
        for f, x in enumerate(frames):
            full = band_limit(np.asarray(x, dtype=float), MIPS[0], SIZES[0])
            gain = 1.0 / max(1e-9, np.abs(full).max())
            for m, h in enumerate(MIPS):
                y = band_limit(np.asarray(x, dtype=float), h, SIZES[m]) * gain
                y = np.clip(y, -1, 1)
                q = quantize(y)
                mips[m][f] = list(q) + [q[0]]  # guard sample
        data.append((name, mips))
    return data


def write(data):
    n = len(data)
    frame_bytes = [sz + 1 for sz in SIZES]
    mip_offset = [sum(FRAMES * fb for fb in frame_bytes[:m]) for m in range(len(SIZES))]
    table_bytes = sum(FRAMES * fb for fb in frame_bytes)
    h = f"""// Generated by tools/bass_wavetables.py -- do not edit.
#ifndef BASS_WAVETABLES_H_
#define BASS_WAVETABLES_H_

#include <avr/pgmspace.h>
#include "avrlib/base.h"

namespace bass {{

static const uint8_t kNumWavetables = {n};
static const uint8_t kWavetableFrames = {FRAMES};
static const uint8_t kWavetableMips = {len(MIPS)};
// Mip m: frames of (128 >> m) samples + 1 guard, at byte offset
// kWavetableMipOffset[m] in the table.
static const uint16_t kWavetableMip1Offset = {mip_offset[1]};
static const uint16_t kWavetableMip2Offset = {mip_offset[2]};
static const uint16_t kWavetableBytes = {table_bytes};
// Note thresholds for mip 1 and mip 2.
static const uint8_t kWavetableMip1Note = 64;
static const uint8_t kWavetableMip2Note = 80;

// One array per table (AVR objects are limited to 32 kB).
extern const prog_uint8_t* const wavetable_ptr[] PROGMEM;

}}  // namespace bass

#endif  // BASS_WAVETABLES_H_
"""
    lines = ["// Generated by tools/bass_wavetables.py -- do not edit.",
             '#include "bass/wavetables.h"', "", "namespace bass {", ""]
    for name, mips in data:
        lines.append(f"static const prog_uint8_t wt_{name}[] PROGMEM = {{")
        for m, frames in enumerate(mips):
            lines.append(f"  // mip {m} ({MIPS[m]} harmonics)")
            for f, fr in enumerate(frames):
                for i in range(0, len(fr), 16):
                    lines.append("  " + ", ".join(str(v) for v in fr[i:i + 16]) + ",")
        lines += ["};", ""]
    lines.append("const prog_uint8_t* const wavetable_ptr[] PROGMEM = {")
    lines += [f"  wt_{name}," for name, _ in data]
    lines += ["};", "", "}  // namespace bass", ""]
    with open(os.path.join(OUT_DIR, 'wavetables.h'), 'w') as fh:
        fh.write(h)
    with open(os.path.join(OUT_DIR, 'wavetables.cc'), 'w') as fh:
        fh.write("\n".join(lines))
    print(f"{n} tables x {table_bytes} B = {n * table_bytes} bytes")


if __name__ == '__main__':
    write(build())
