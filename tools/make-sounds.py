#!/usr/bin/env python3
"""Notification sounds, computed (assets/sounds/*.ogg): needs numpy and ffmpeg.

    tools/make-sounds.py assets/sounds
"""
import subprocess
import sys
from pathlib import Path

import numpy as np

RATE = 48000


def tone(length, freq, decay, attack=0.004, bend=0.0, partials=((1, 1.0),)):
    """A struck tone: partials (ratio, level) that ring down, higher ones faster."""
    t = np.arange(int(length * RATE)) / RATE
    f = freq * (1 + bend * np.exp(-t / 0.03))
    phase = 2 * np.pi * np.cumsum(f) / RATE
    out = sum(a * np.sin(phase * r) * np.exp(-t * r**0.7 / decay) for r, a in partials)
    return out * np.minimum(1, t / attack)


def mix(length, *parts):
    out = np.zeros(int(length * RATE))
    for at, level, sound in parts:
        i = int(at * RATE)
        n = min(len(sound), len(out) - i)
        out[i:i + n] += level * sound[:n]
    return out


SOFT = ((1, 1.0), (2, 0.18), (3, 0.05))
BELL = ((1, 1.0), (2.0, 0.5), (2.76, 0.3), (5.4, 0.18), (8.9, 0.06))
GLASS = ((1, 1.0), (2.32, 0.45), (4.25, 0.25), (6.63, 0.1))


def noise(length, decay, seed=1):
    t = np.arange(int(length * RATE)) / RATE
    n = np.random.default_rng(seed).standard_normal(len(t))
    n = np.convolve(n, np.ones(24) / 24, "same")   # dull it
    return n * np.exp(-t / decay)


SOUNDS = {
    # two falling drops, the second higher
    "drop": mix(0.6, (0, 0.8, tone(0.3, 620, 0.06, bend=-0.35, partials=SOFT)),
                (0.11, 1.0, tone(0.45, 930, 0.09, bend=-0.3, partials=SOFT))),
    "bell": mix(1.5, (0, 1.0, tone(1.5, 1046.5, 0.32, partials=BELL))),
    # a major sixth opening up: G4 B4 E5
    "chord": mix(1.2, *((i * 0.07, 0.8, tone(1.0, f, 0.24, partials=SOFT))
                        for i, f in enumerate((392.0, 493.9, 659.3)))),
    "knock": mix(0.45, *((at, 1.0, tone(0.2, 190, 0.035, attack=0.001, bend=0.6, partials=((1, 1.0), (2.4, 0.4)))
                          + 1.2 * noise(0.2, 0.008, seed)) for seed, at in ((1, 0.0), (2, 0.14)))),
    "glass": mix(1.3, (0, 0.8, tone(1.2, 1568, 0.22, attack=0.001, partials=GLASS)),
                 (0.09, 0.7, tone(1.2, 2093, 0.26, attack=0.001, partials=GLASS))),
    # four quick rising notes
    "spark": mix(0.8, *((i * 0.055, 0.7, tone(0.5, f, 0.1, partials=SOFT))
                        for i, f in enumerate((783.99, 987.77, 1174.66, 1567.98)))),
}

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
for name, wave in SOUNDS.items():
    fade = int(0.04 * RATE)
    wave[-fade:] *= np.linspace(1, 0, fade)
    # the same loudness for all (RMS of the loudest 100 ms), and no clipping
    win = RATE // 10
    rms = np.sqrt(np.convolve(wave**2, np.ones(win) / win, "valid").max())
    wave = wave * min(0.2 / rms, 0.85 / np.abs(wave).max())
    pcm = (wave * 32767).astype("<i2").tobytes()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", "1", "-i", "-",
                    "-c:a", "libopus", "-b:a", "64k", "-fflags", "+bitexact", "-flags", "+bitexact",
                    str(out / f"{name}.ogg")], input=pcm, check=True)
