"""EQ and filter designs.

Peaking and shelving filters follow the RBJ Audio EQ Cookbook (minimum phase,
like an analogue EQ). High/low-pass filters are Butterworth. Designs return
second-order sections so they can be checked with `scipy.signal.sosfreqz`.
"""

from __future__ import annotations

import math

import numpy as np
from scipy import signal


def _check_freq(freq_hz: float, sr: int) -> float:
    nyq = sr / 2.0
    if not (0.0 < freq_hz < nyq * 0.98):
        raise ValueError(f"frequency {freq_hz} Hz must be between 0 and {nyq * 0.98:.0f} Hz at {sr} Hz")
    return freq_hz


def peaking_sos(freq_hz: float, gain_db: float, q: float, sr: int) -> np.ndarray:
    _check_freq(freq_hz, sr)
    a = 10.0 ** (gain_db / 40.0)
    w0 = 2.0 * math.pi * freq_hz / sr
    alpha = math.sin(w0) / (2.0 * q)
    cw = math.cos(w0)
    b = [1 + alpha * a, -2 * cw, 1 - alpha * a]
    aa = [1 + alpha / a, -2 * cw, 1 - alpha / a]
    return _norm(b, aa)


def shelf_sos(kind: str, freq_hz: float, gain_db: float, sr: int, slope: float = 1.0) -> np.ndarray:
    """RBJ low/high shelf; `freq_hz` is the midpoint (half the gain in dB)."""
    _check_freq(freq_hz, sr)
    a = 10.0 ** (gain_db / 40.0)
    w0 = 2.0 * math.pi * freq_hz / sr
    cw, sw = math.cos(w0), math.sin(w0)
    alpha = sw / 2.0 * math.sqrt((a + 1 / a) * (1 / slope - 1) + 2)
    sa = 2 * math.sqrt(a) * alpha
    if kind == "low":
        b = [a * ((a + 1) - (a - 1) * cw + sa), 2 * a * ((a - 1) - (a + 1) * cw), a * ((a + 1) - (a - 1) * cw - sa)]
        aa = [(a + 1) + (a - 1) * cw + sa, -2 * ((a - 1) + (a + 1) * cw), (a + 1) + (a - 1) * cw - sa]
    elif kind == "high":
        b = [a * ((a + 1) + (a - 1) * cw + sa), -2 * a * ((a - 1) + (a + 1) * cw), a * ((a + 1) + (a - 1) * cw - sa)]
        aa = [(a + 1) - (a - 1) * cw + sa, 2 * ((a - 1) - (a + 1) * cw), (a + 1) - (a - 1) * cw - sa]
    else:
        raise ValueError("kind must be 'low' or 'high'")
    return _norm(b, aa)


def butter_sos(kind: str, freq_hz: float, order: int, sr: int) -> np.ndarray:
    _check_freq(freq_hz, sr)
    return signal.butter(order, freq_hz, btype=kind, fs=sr, output="sos")


def _norm(b, a) -> np.ndarray:
    b = np.asarray(b, dtype=np.float64) / a[0]
    a = np.asarray(a, dtype=np.float64) / a[0]
    return np.concatenate([b, a])[None, :]


def apply_sos(x: np.ndarray, sos: np.ndarray) -> np.ndarray:
    return signal.sosfilt(sos, x, axis=0)


def apply_sos_zero_phase(x: np.ndarray, sos: np.ndarray) -> np.ndarray:
    """Forward-backward filtering: magnitude squared, no phase shift."""
    padlen = min(x.shape[0] - 1, 6 * 1024)
    if padlen < 1:
        return x.copy()
    return signal.sosfiltfilt(sos, x, axis=0, padlen=padlen)


def response_db(sos: np.ndarray, freqs_hz: np.ndarray, sr: int) -> np.ndarray:
    _, h = signal.sosfreqz(sos, worN=np.asarray(freqs_hz, dtype=np.float64), fs=sr)
    return 20.0 * np.log10(np.maximum(np.abs(h), 1e-300))
