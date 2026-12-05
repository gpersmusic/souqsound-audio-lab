"""Known test signals with analytically known measurements."""

from __future__ import annotations

import numpy as np


def db_to_amp(db: float) -> float:
    return 10.0 ** (db / 20.0)


def sine(freq: float, seconds: float, sr: int, peak_dbfs: float = 0.0, phase: float = 0.0) -> np.ndarray:
    t = np.arange(int(round(seconds * sr))) / sr
    return db_to_amp(peak_dbfs) * np.sin(2 * np.pi * freq * t + phase)


def fade(x: np.ndarray, sr: int, seconds: float = 0.05) -> np.ndarray:
    n = int(seconds * sr)
    w = np.ones(len(x))
    ramp = 0.5 - 0.5 * np.cos(np.linspace(0, np.pi, n))
    w[:n] = ramp
    w[-n:] = ramp[::-1]
    return x * w


def stereo(left: np.ndarray, right: np.ndarray | None = None) -> np.ndarray:
    return np.stack([left, left if right is None else right], axis=1)


def white_noise(seconds: float, sr: int, rms_dbfs: float, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    return rng.standard_normal(int(seconds * sr)) * db_to_amp(rms_dbfs)


def pink_noise(seconds: float, sr: int, rms_dbfs: float, seed: int) -> np.ndarray:
    """Pink noise by 1/sqrt(f) spectral shaping of white noise."""
    n = int(seconds * sr)
    rng = np.random.default_rng(seed)
    spec = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1 / sr)
    f[0] = f[1]
    spec /= np.sqrt(f)
    x = np.fft.irfft(spec, n)
    x /= np.sqrt(np.mean(x**2))
    return x * db_to_amp(rms_dbfs)


def impulse(seconds: float, sr: int, at_seconds: float, amp: float = 1.0) -> np.ndarray:
    x = np.zeros(int(seconds * sr))
    x[int(at_seconds * sr)] = amp
    return x


def sequence(parts: list[tuple[float, float]], sr: int, freq: float = 1000.0) -> np.ndarray:
    """Concatenate 1 kHz sine segments [(seconds, peak_dbfs), ...] (EBU test style)."""
    return np.concatenate([sine(freq, s, sr, lvl) for s, lvl in parts])
