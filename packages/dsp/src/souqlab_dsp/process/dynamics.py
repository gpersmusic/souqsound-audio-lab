"""Compressor, de-esser and true-peak limiter.

The per-sample envelope loops are compiled with numba. All detectors are
stereo-linked (the louder channel drives both), so the stereo image does not
shift when gain is reduced.
"""

from __future__ import annotations

import math

import numpy as np
from numba import njit
from scipy.ndimage import minimum_filter1d

from ..truepeak import oversample, oversampling_factor
from .filters import apply_sos_zero_phase, butter_sos


def time_coef(ms: float, sr: int) -> float:
    """One-pole coefficient reaching 1 - 1/e of a step in `ms` milliseconds."""
    if ms <= 0:
        return 0.0
    return math.exp(-1.0 / (ms * 1e-3 * sr))


@njit(cache=True)
def _gain_reduction_db(level_db, threshold_db, ratio, knee_db, attack_c, release_c):
    """Static curve (soft knee) then a smooth decoupled peak detector on the
    gain reduction (Giannoulis, Massberg & Reiss, JAES 2012): the release stage
    holds the peak reduction between waveform peaks, the attack stage smooths
    its rise. Returns gain reduction in dB (>= 0)."""
    n = level_db.shape[0]
    out = np.empty(n)
    slope = 1.0 - 1.0 / ratio
    half = knee_db / 2.0
    y1 = 0.0
    y = 0.0
    for i in range(n):
        over = level_db[i] - threshold_db
        if knee_db > 0.0 and -half < over < half:
            gr = slope * (over + half) * (over + half) / (2.0 * knee_db)
        elif over >= half:
            gr = slope * over
        else:
            gr = 0.0
        r = release_c * y1 + (1.0 - release_c) * gr
        y1 = gr if gr > r else r
        y = attack_c * y + (1.0 - attack_c) * y1
        out[i] = y
    return out


def _linked_level_db(x: np.ndarray) -> np.ndarray:
    a = np.abs(x).max(axis=1) if x.ndim == 2 else np.abs(x)
    return 20.0 * np.log10(np.maximum(a, 1e-12))


def compressor(x: np.ndarray, sr: int, *, threshold_db: float, ratio: float, attack_ms: float,
               release_ms: float, knee_db: float = 0.0, makeup_db: float = 0.0, mix: float = 1.0
               ) -> tuple[np.ndarray, dict]:
    level = _linked_level_db(x)
    gr = _gain_reduction_db(level, float(threshold_db), float(ratio), float(knee_db),
                            time_coef(attack_ms, sr), time_coef(release_ms, sr))
    g = 10.0 ** ((makeup_db - gr) / 20.0)
    wet = x * g[:, None]
    y = wet if mix >= 1.0 else (mix * wet + (1.0 - mix) * x)
    return y, {"max_gain_reduction_db": float(gr.max()) if gr.size else 0.0,
               "mean_gain_reduction_db": float(gr.mean()) if gr.size else 0.0}


def deesser(x: np.ndarray, sr: int, *, freq_hz: float, threshold_db: float, ratio: float = 4.0,
            max_reduction_db: float = 10.0, attack_ms: float = 1.0, release_ms: float = 60.0
            ) -> tuple[np.ndarray, dict]:
    """Split-band de-esser: only the band above `freq_hz` is turned down, and
    only while it is above the threshold. out = x - (1 - g) * hf, so with no
    gain reduction the output is exactly the input."""
    hf = apply_sos_zero_phase(x, butter_sos("highpass", freq_hz, 4, sr))
    level = _linked_level_db(hf)
    gr = _gain_reduction_db(level, float(threshold_db), float(ratio), 0.0,
                            time_coef(attack_ms, sr), time_coef(release_ms, sr))
    np.minimum(gr, max_reduction_db, out=gr)
    g = 10.0 ** (-gr / 20.0)
    y = x - (1.0 - g)[:, None] * hf
    active = gr > 0.5
    return y, {"max_gain_reduction_db": float(gr.max()) if gr.size else 0.0,
               "active_share": float(active.mean()) if gr.size else 0.0}


@njit(cache=True)
def _release(g_target, release_c):
    n = g_target.shape[0]
    out = np.empty(n)
    g = 1.0
    for i in range(n):
        # recover towards 1 with the release time, never above what is required
        g = release_c * g + (1.0 - release_c) * 1.0
        if g_target[i] < g:
            g = g_target[i]
        out[i] = g
    return out


def _required_gain(x: np.ndarray, sr: int, ceiling_lin: float) -> np.ndarray:
    up = oversampling_factor(sr)
    ov = np.abs(oversample(x, up))
    if ov.ndim == 2:
        ov = ov.max(axis=1)
    frames = x.shape[0]
    ov = ov[: frames * up]
    if ov.shape[0] < frames * up:
        ov = np.pad(ov, (0, frames * up - ov.shape[0]))
    per = ov.reshape(frames, up).max(axis=1)
    # include the neighbouring samples' inter-sample peaks
    per = np.maximum(per, np.concatenate([[0.0], per[:-1]]))
    per = np.maximum(per, np.concatenate([per[1:], [0.0]]))
    return np.minimum(1.0, ceiling_lin / np.maximum(per, 1e-12))


def limiter(x: np.ndarray, sr: int, *, ceiling_dbtp: float = -1.0, lookahead_ms: float = 1.5,
            release_ms: float = 80.0, max_passes: int = 6) -> tuple[np.ndarray, dict]:
    """Look-ahead true-peak limiter (zero latency: the gain curve is computed
    offline from future samples).

    The gain never exceeds what each sample requires: a forward minimum over
    the look-ahead window followed by a moving average of the same length is
    always below the requirement at every sample. Gain changes can create new
    inter-sample peaks, so the output is re-measured and, if it still exceeds
    the ceiling, limited again with the measured overshoot (at most
    `max_passes` passes). The final true peak is reported, never assumed."""
    from ..truepeak import measure_true_peak, strict_true_peak

    look = max(1, int(round(lookahead_ms * 1e-3 * sr)))
    rel = time_coef(release_ms, sr)
    target = float(ceiling_dbtp) - 0.0005  # a hair under, so rounding can never leave it above
    y = x
    total_gr = np.zeros(x.shape[0])
    tp = strict = None
    passes = 0
    for passes in range(1, max_passes + 1):
        req = _required_gain(y, sr, 10.0 ** (target / 20.0))
        # forward minimum over [i, i + look]
        m = _forward_min(req, look)
        s = _backward_mean(m, look)
        g = _release(np.minimum(s, req), rel)
        y = y * g[:, None]
        total_gr += -20.0 * np.log10(np.maximum(g, 1e-12))
        tp = measure_true_peak(y, sr, np.array([0, y.shape[0]])).true_peak_dbtp
        strict = strict_true_peak(y, sr)
        worst = max(v for v in (tp, strict, -np.inf) if v is not None)
        if worst <= ceiling_dbtp:
            break
        target -= (worst - ceiling_dbtp) + 0.005
    worst = max((v for v in (tp, strict) if v is not None), default=None)
    return y, {"max_gain_reduction_db": float(total_gr.max()) if total_gr.size else 0.0,
               "mean_gain_reduction_db": float(total_gr.mean()) if total_gr.size else 0.0,
               "share_over_1db": float((total_gr > 1.0).mean()) if total_gr.size else 0.0,
               # the higher of the BS.1770 reading and the stricter 8x estimate
               "output_true_peak_dbtp": worst, "bs1770_true_peak_dbtp": tp, "passes": passes}


def _forward_min(a: np.ndarray, look: int) -> np.ndarray:
    """m[i] = min(a[i : i + look + 1]); past the end the last value repeats."""
    n, size = a.shape[0], look + 1
    padded = np.concatenate([a, np.full(look, a[-1] if n else 1.0)])
    c = minimum_filter1d(padded, size=size, mode="nearest")  # window starts at j - size // 2
    return c[size // 2: size // 2 + n]


def _backward_mean(m: np.ndarray, look: int) -> np.ndarray:
    """s[i] = mean(m[i - look : i + 1]); before the start the first value repeats."""
    n, size = m.shape[0], look + 1
    padded = np.concatenate([np.full(look, m[0] if n else 1.0), m])
    cs = np.concatenate([[0.0], np.cumsum(padded)])
    return (cs[size: size + n] - cs[:n]) / size
