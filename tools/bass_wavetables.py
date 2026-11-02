#!/usr/bin/env python3
"""Generate the Shruthi BASS wavetables (firmware/bass/wavetables.{h,cc}).

Each table has 16 frames of 128 samples (+1 guard sample for interpolation),
stored at 3 mip levels band-limited to 64 / 21 / 7 harmonics. The oscillator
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
SIZE = 128        # stored samples per frame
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
    ('digital', table_digital),
]

# ---- band-limiting and quantization ----------------------------------------


def band_limit(x, harmonics):
    spec = np.fft.rfft(x)
    spec[0] = 0  # no DC
    spec[harmonics + 1:] = 0
    # Resynthesize at SIZE samples (exact for harmonics < SIZE / 2).
    small = np.zeros(SIZE // 2 + 1, dtype=complex)
    small[:harmonics + 1] = spec[:harmonics + 1]
    return np.fft.irfft(small, SIZE) * (SIZE / N)


def quantize(x):
    return np.clip(np.round(127.5 + x * 127.0), 0, 255).astype(int)


def build():
    data = []  # [table][mip][frame] -> 129 bytes
    for name, fn in TABLES:
        frames = fn()
        assert len(frames) == FRAMES, name
        mips = [[None] * FRAMES for _ in MIPS]
        for f, x in enumerate(frames):
            full = band_limit(np.asarray(x, dtype=float), MIPS[0])
            gain = 1.0 / max(1e-9, np.abs(full).max())
            for m, h in enumerate(MIPS):
                y = band_limit(np.asarray(x, dtype=float), h) * gain
                y = np.clip(y, -1, 1)
                q = quantize(y)
                mips[m][f] = list(q) + [q[0]]  # guard sample
        data.append((name, mips))
    return data


def write(data):
    n = len(data)
    frame_bytes = SIZE + 1
    mip_bytes = FRAMES * frame_bytes
    table_bytes = len(MIPS) * mip_bytes
    h = f"""// Generated by tools/bass_wavetables.py -- do not edit.
#ifndef BASS_WAVETABLES_H_
#define BASS_WAVETABLES_H_

#include <avr/pgmspace.h>
#include "avrlib/base.h"

namespace bass {{

static const uint8_t kNumWavetables = {n};
static const uint8_t kWavetableFrames = {FRAMES};
static const uint8_t kWavetableMips = {len(MIPS)};
static const uint16_t kWavetableFrameBytes = {frame_bytes};
static const uint16_t kWavetableMipBytes = {mip_bytes};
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
    print(f"{n} tables x {len(MIPS)} mips x {FRAMES} frames x {frame_bytes} B = {n * table_bytes} bytes")


if __name__ == '__main__':
    write(build())
