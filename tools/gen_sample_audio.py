#!/usr/bin/env python3
"""Generates the sound effects and music used by samples/Sandbox (MIT, like the rest of the repo).

Run from the repository root:  python3 tools/gen_sample_audio.py
Writes 16-bit mono WAV files into samples/Sandbox/Assets/Audio/. Output is deterministic.
No third-party modules.
"""

import math
import os
import random
import struct
import wave

OUT = os.path.join("samples", "Sandbox", "Assets", "Audio")
RATE = 22050


def write(name, samples):
    path = os.path.join(OUT, name)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000)) for s in samples))


def square(phase):
    return 1.0 if (phase % 1.0) < 0.5 else -1.0


def tone(freqs, duration, volume=0.35, wave_fn=square, decay=6.0):
    """A sequence of notes played back to back (each `duration` seconds), with a fast decay."""
    out = []
    for f in freqs:
        n = int(duration * RATE)
        phase = 0.0
        for i in range(n):
            t = i / RATE
            env = math.exp(-decay * t) * min(1.0, i / 40.0)
            out.append(wave_fn(phase) * volume * env)
            phase += f / RATE
    return out


def coin():
    # Two quick notes up (B5 -> E6), the classic pickup shape.
    write("coin.wav", tone([987.77], 0.07, decay=4.0) + tone([1318.51], 0.28, decay=9.0))


def jump():
    # A square wave sliding up.
    n = int(0.22 * RATE)
    out, phase = [], 0.0
    for i in range(n):
        t = i / RATE
        f = 300.0 + 900.0 * (t / 0.22)
        out.append(square(phase) * 0.3 * math.exp(-5.0 * t) * min(1.0, i / 40.0))
        phase += f / RATE
    write("jump.wav", out)


def hit():
    # Noise burst for landing on an enemy.
    rnd = random.Random(5)
    n = int(0.18 * RATE)
    write("hit.wav", [(rnd.random() * 2 - 1) * 0.4 * math.exp(-18.0 * i / RATE) for i in range(n)])


def music():
    """An 8-bar loop: bass on triangle, arpeggio on square. Loops seamlessly (whole bars)."""
    bpm = 132
    beat = 60.0 / bpm
    step = beat / 4  # sixteenth notes
    chords = [  # (bass, arpeggio) in Hz: C, Am, F, G
        (65.41, [261.63, 329.63, 392.00, 523.25]),
        (55.00, [220.00, 261.63, 329.63, 440.00]),
        (43.65, [174.61, 220.00, 261.63, 349.23]),
        (49.00, [196.00, 246.94, 293.66, 392.00]),
    ]
    total = int(len(chords) * 2 * 16 * step * RATE)
    out = [0.0] * total
    tri = lambda p: 4.0 * abs((p % 1.0) - 0.5) - 1.0
    for bar in range(len(chords) * 2):
        bass, arp = chords[bar // 2 % len(chords)]
        for s in range(16):
            start = int((bar * 16 + s) * step * RATE)
            n = int(step * RATE)
            f = arp[[0, 1, 2, 3, 2, 1][s % 6]]
            for i in range(n):
                t = i / RATE
                if start + i < total:
                    out[start + i] += square(f * t) * 0.09 * math.exp(-10.0 * t)
            if s % 4 == 0:  # bass on every beat
                n = int(beat * RATE)
                for i in range(n):
                    if start + i < total:
                        out[start + i] += tri(bass * 2 * i / RATE) * 0.22 * (1.0 - i / n)
    write("music.wav", out)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    coin()
    jump()
    hit()
    music()
    print("wrote", ", ".join(sorted(os.listdir(OUT))))
