"""The sample's sounds, worked out from fixed seeds."""

from __future__ import annotations

import io
import wave

import numpy as np

RATE = 22050


def wav(samples: np.ndarray) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(samples, -1, 1) * 32767).astype("<i2").tobytes())
    return buf.getvalue()


def times(seconds: float) -> np.ndarray:
    return np.arange(int(RATE * seconds)) / RATE


def noise(seconds: float, low: float, high: float, seed: int) -> np.ndarray:
    """Noise between two frequencies (it loops without a seam)."""
    n = int(RATE * seconds)
    spectrum = np.fft.rfft(np.random.default_rng(seed).normal(size=n))
    f = np.fft.rfftfreq(n, 1 / RATE)
    spectrum *= np.exp(-(np.maximum(f - high, 0) / (high * 0.4 + 1)) ** 2) * np.exp(-(np.maximum(low - f, 0) / (low * 0.4 + 1)) ** 2)
    out = np.fft.irfft(spectrum, n)
    return out / np.abs(out).max()


def bell(note: float, seconds: float, decay: float) -> np.ndarray:
    t = times(seconds)
    return sum(np.sin(2 * np.pi * note * k * t) * a * np.exp(-decay * k ** 0.7 * t) for k, a in ((1, 0.6), (2.0, 0.25), (3.01, 0.12), (4.2, 0.06))) * np.minimum(1, t * 200)


def put(track: np.ndarray, at: float, sound: np.ndarray, wrap: bool = False) -> None:
    i = int(at * RATE)
    if wrap:
        np.add.at(track, (np.arange(len(sound)) + i) % len(track), sound)
    else:
        n = min(len(sound), len(track) - i)
        track[i:i + n] += sound[:n]


def hz(semitones: float) -> float:
    return 440.0 * 2 ** (semitones / 12)


def step(seed: int) -> np.ndarray:
    t = times(0.16)
    return (noise(0.16, 300, 2600, seed) * np.exp(-34 * t) * 0.28 + noise(0.16, 60, 220, seed + 9) * np.exp(-40 * t) * 0.35) * np.minimum(1, t * 400)


def chime(notes, gap: float, seconds: float, volume: float = 0.35) -> np.ndarray:
    out = np.zeros(int(RATE * (seconds + gap * len(notes))))
    for i, n in enumerate(notes):
        put(out, i * gap, bell(hz(n), seconds, 4.5) * volume)
    return out


def stream() -> np.ndarray:
    s = 6.0
    t = times(s)
    wave_ = 0.75 + 0.25 * np.sin(2 * np.pi * t / s * 3) * np.sin(2 * np.pi * t / s * 2)
    return noise(s, 350, 2200, 21) * 0.2 * wave_ + noise(s, 90, 300, 22) * 0.14


def forest() -> np.ndarray:
    """Wind in the leaves and a few birds."""
    s = 16.0
    t = times(s)
    out = noise(s, 200, 1200, 31) * 0.10 * (0.6 + 0.4 * np.sin(2 * np.pi * t / s)) + noise(s, 2500, 5200, 32) * 0.022 * (0.5 + 0.5 * np.sin(2 * np.pi * t / s * 2 + 1))
    rng = np.random.default_rng(33)
    for at in (1.2, 4.9, 5.6, 9.4, 12.8, 13.3):
        base = rng.uniform(2600, 3900)
        for k in range(rng.integers(2, 5)):
            u = times(0.09)
            chirp = np.sin(2 * np.pi * (base * u + rng.uniform(-1, 1) * 5200 * u ** 2)) * np.sin(np.pi * u / 0.09) ** 2
            put(out, at + k * 0.13, chirp * 0.045, wrap=True)
    return out


def music() -> np.ndarray:
    """A slow tune for harp and strings, in D: eight bars that loop."""
    beat = 0.72
    bars = [(-7, (-7, 0, 5, 9, 12)), (-12, (-12, -5, 0, 4, 7)), (-10, (-10, -3, 2, 5, 9)), (-14, (-14, -7, -2, 2, 5)),
            (-7, (-7, 0, 5, 9, 12)), (-5, (-5, 2, 7, 11, 14)), (-14, (-14, -7, -2, 2, 5)), (-12, (-12, -5, 0, 4, 10))]
    out = np.zeros(int(RATE * beat * 4 * len(bars)))
    for b, (root, notes) in enumerate(bars):
        start = b * 4 * beat
        t = times(4 * beat + 1.2)
        swell = np.minimum(1, t / 1.1) * np.minimum(1, (t[-1] - t) / 1.2)
        for n in (root - 12, notes[2] - 12, notes[3] - 12):
            f = hz(n)
            pad = sum(np.sin(2 * np.pi * f * k * t * (1 + d) + k) / k ** 1.7 for k in (1, 2, 3) for d in (-0.0016, 0.0016))
            put(out, start, pad * swell * 0.028, wrap=True)
        for i, k in enumerate((0, 2, 3, 4, 3, 2, 3, 1)):
            put(out, start + i * beat / 2, bell(hz(notes[k]), 1.8, 3.2) * (0.13 if i % 2 == 0 else 0.09), wrap=True)
    for at, n, long in ((4, 17, 2), (6, 14, 2), (10, 12, 1), (11, 14, 1), (12, 9, 3), (20, 17, 2), (22, 19, 2), (25, 16, 1), (26, 14, 1), (27, 12, 1), (28, 9, 3)):
        put(out, at * beat, bell(hz(n), 1.2 + long * 0.4, 2.2) * 0.12, wrap=True)
    return out / np.abs(out).max() * 0.6


def rumble() -> np.ndarray:
    t = times(2.6)
    return noise(2.6, 30, 160, 41) * np.minimum(1, t * 3) * np.minimum(1, (2.6 - t) * 1.2) * 0.75


def splash() -> np.ndarray:
    t = times(0.7)
    return noise(0.7, 400, 4200, 51) * np.exp(-6 * t) * np.minimum(1, t * 90) * 0.5


def flame() -> np.ndarray:
    t = times(0.6)
    return noise(0.6, 200, 1500, 61) * np.exp(-7 * t) * np.minimum(1, t * 25) * 0.4


SOUNDS = {
    "step1": lambda: step(1), "step2": lambda: step(2), "step3": lambda: step(3),
    "jump": lambda: noise(0.18, 400, 1600, 5) * np.sin(np.pi * times(0.18) / 0.18) * 0.16,
    "star": lambda: chime((17, 21, 24, 29), 0.08, 0.9),
    "lantern": lambda: np.concatenate([flame(), np.zeros(RATE // 2)]) + np.pad(chime((9, 14), 0.12, 0.7, 0.2), (0, 10 ** 5))[:int(RATE * 0.6) + RATE // 2],
    "out": lambda: chime((5, 2, -3), 0.2, 0.9, 0.22),
    "splash": splash, "rumble": rumble, "stream": stream, "forest": forest, "music": music,
    "win": lambda: chime((5, 9, 12, 17, 21, 24), 0.16, 2.2, 0.28),
}
