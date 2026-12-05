"""Stereo image and phase measurements.

Correlation is the normalised cross-correlation of L and R without mean
removal (the convention of hardware phase-correlation meters):
    r = sum(L*R) / sqrt(sum(L^2) * sum(R^2))
+1 = identical channels, 0 = unrelated, -1 = one channel polarity-inverted.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from scipy import signal

from .blocks import iter_subblock_groups, reduce_subblocks

LOW_BAND_HZ = 150.0
WINDOW_SUBBLOCKS = 4  # 400 ms
ACTIVE_WINDOW_DBFS = -50.0  # windows quieter than this are ignored


@dataclass
class StereoResult:
    correlation: float | None
    low_band_correlation: float | None
    min_window_correlation: float | None
    negative_correlation_share: float | None  # share of active 400 ms windows with r < 0
    balance_db: float | None  # L minus R level, dB (positive = left louder)
    side_to_mid_db: float | None
    mono_fold_down_db: float | None  # level change when summed to mono
    window_correlation: np.ndarray  # per 100 ms hop, NaN where inactive


def _corr(lr: float, ll: float, rr: float) -> float | None:
    d = np.sqrt(ll * rr)
    return float(lr / d) if d > 0 else None


def measure_stereo(samples: np.ndarray, sample_rate: int, bounds: np.ndarray) -> StereoResult | None:
    if samples.shape[1] != 2:
        return None
    n_sub = max(len(bounds) - 1, 0)
    sums = np.zeros((n_sub, 3))  # LL, RR, LR per sub-block
    low = np.zeros(3)
    sos = signal.butter(4, LOW_BAND_HZ, btype="lowpass", fs=sample_rate, output="sos")
    zi = np.zeros((sos.shape[0], 2, 2))
    for g0, g1 in iter_subblock_groups(bounds):
        seg = samples[bounds[g0] : bounds[g1]]
        L, R = seg[:, 0], seg[:, 1]
        prod = np.stack([L * L, R * R, L * R], axis=1)
        sums[g0:g1] = reduce_subblocks(prod, bounds, g0, g1)
        lp, zi = signal.sosfilt(sos, seg, axis=0, zi=zi)
        low += [np.dot(lp[:, 0], lp[:, 0]), np.dot(lp[:, 1], lp[:, 1]), np.dot(lp[:, 0], lp[:, 1])]
    if n_sub == 0:
        return None
    ll, rr, lr = sums.sum(axis=0)
    total_frames = float(bounds[-1])

    # sliding 400 ms windows
    c = np.vstack([np.zeros(3), np.cumsum(sums, axis=0)])
    win_corr = np.full(max(n_sub - WINDOW_SUBBLOCKS + 1, 0), np.nan)
    if win_corr.size:
        w = c[WINDOW_SUBBLOCKS:] - c[:-WINDOW_SUBBLOCKS]
        lengths = (bounds[WINDOW_SUBBLOCKS:] - bounds[:-WINDOW_SUBBLOCKS]).astype(float)
        ms = (w[:, 0] + w[:, 1]) / (2.0 * lengths)
        active = ms > 10.0 ** (ACTIVE_WINDOW_DBFS / 10.0)
        denom = np.sqrt(w[:, 0] * w[:, 1])
        ok = active & (denom > 0)
        win_corr[ok] = w[ok, 2] / denom[ok]
    valid = win_corr[np.isfinite(win_corr)]

    mid = (ll + rr + 2 * lr) / 4.0
    side = (ll + rr - 2 * lr) / 4.0
    mono = (ll + rr + 2 * lr) / 4.0  # (L+R)/2 squared
    stereo_avg = (ll + rr) / 2.0
    db = lambda a, b: float(10 * np.log10(a / b)) if a > 0 and b > 0 else None  # noqa: E731
    del total_frames
    return StereoResult(
        correlation=_corr(lr, ll, rr),
        low_band_correlation=_corr(low[2], low[0], low[1]),
        min_window_correlation=float(valid.min()) if valid.size else None,
        negative_correlation_share=float(np.mean(valid < 0)) if valid.size else None,
        balance_db=db(ll, rr),
        side_to_mid_db=db(side, mid) if side > 0 else None,
        mono_fold_down_db=db(mono, stereo_avg),
        window_correlation=win_corr,
    )
