"""Mid/side tools. Mono input passes through unchanged."""

from __future__ import annotations

import numpy as np

from .filters import apply_sos_zero_phase, butter_sos


def bass_mono(x: np.ndarray, sr: int, *, freq_hz: float = 120.0, amount: float = 1.0) -> tuple[np.ndarray, dict]:
    """Removes side (L-R) content below `freq_hz` with a zero-phase low-pass,
    so the low end becomes centred. amount=0 returns the input exactly."""
    if x.shape[1] != 2 or amount <= 0:
        return x.copy(), {"applied": False}
    mid = 0.5 * (x[:, 0] + x[:, 1])
    side = 0.5 * (x[:, 0] - x[:, 1])
    low_side = apply_sos_zero_phase(side[:, None], butter_sos("lowpass", freq_hz, 4, sr))[:, 0]
    side = side - amount * low_side
    return np.stack([mid + side, mid - side], axis=1), {"applied": True}


def stereo_width(x: np.ndarray, sr: int, *, width: float = 1.0) -> tuple[np.ndarray, dict]:
    """Scales the side signal: 0 = mono, 1 = unchanged, up to 2 = twice as wide."""
    if x.shape[1] != 2 or width == 1.0:
        return x.copy(), {"applied": False}
    mid = 0.5 * (x[:, 0] + x[:, 1])
    side = 0.5 * (x[:, 0] - x[:, 1]) * width
    return np.stack([mid + side, mid - side], axis=1), {"applied": True}
