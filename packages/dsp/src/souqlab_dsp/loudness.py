"""Loudness per ITU-R BS.1770-4, EBU Tech 3341 (momentary/short-term) and
EBU Tech 3342 (loudness range).

Implementation notes
--------------------
* K-weighting is computed analytically for the file's own sample rate (the
  same bilinear-transform design used by libebur128), so it is valid at any
  rate, not just 48 kHz.
* Filtering is done in float64 with second-order sections, chunk by chunk with
  carried filter state, so memory use does not grow with track length beyond
  the decoded buffer itself.
* The signal is reduced to per-channel energy sums over consecutive 100 ms
  sub-blocks. Every BS.1770 quantity is then built from those sums:
  momentary = 4 sub-blocks (400 ms), short-term = 30 sub-blocks (3 s),
  gating blocks = 400 ms with 75 % overlap (100 ms hop).
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from scipy import signal

ABSOLUTE_GATE_LUFS = -70.0
RELATIVE_GATE_LU = -10.0
LRA_RELATIVE_GATE_LU = -20.0
LOUDNESS_OFFSET = -0.691
CHUNK_FRAMES = 1 << 18


def k_weighting_sos(sample_rate: int) -> np.ndarray:
    """Return the two-stage K-weighting filter as second-order sections."""
    fs = float(sample_rate)
    # Stage 1: high-shelf (head acoustic effects)
    f0 = 1681.974450955533
    gain_db = 3.999843853973347
    q = 0.7071752369554196
    k = np.tan(np.pi * f0 / fs)
    vh = 10.0 ** (gain_db / 20.0)
    vb = vh ** 0.4996667741545416
    a0 = 1.0 + k / q + k * k
    shelf_b = [(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0]
    shelf_a = [1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0]
    # Stage 2: RLB high-pass
    f0 = 38.13547087602444
    q = 0.5003270373238773
    k = np.tan(np.pi * f0 / fs)
    a0 = 1.0 + k / q + k * k
    hp_b = [1.0, -2.0, 1.0]
    hp_a = [1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0]
    return np.array([shelf_b + shelf_a, hp_b + hp_a], dtype=np.float64)


def channel_weights(channels: int) -> np.ndarray:
    """BS.1770 channel weights. Mono and stereo channels all weigh 1.0."""
    if channels not in (1, 2):
        raise ValueError("Only mono and stereo are supported")
    return np.ones(channels, dtype=np.float64)


def subblock_bounds(frames: int, sample_rate: int) -> np.ndarray:
    """Sample index boundaries of consecutive 100 ms sub-blocks.

    Boundaries are round(k * fs / 10), which is exact for all common rates
    (44.1k, 48k, 88.2k, 96k, ...). Only complete sub-blocks are included.
    """
    n_sub = int(np.floor(frames * 10 / sample_rate + 1e-9))
    k = np.arange(n_sub + 1)
    bounds = np.round(k * sample_rate / 10.0).astype(np.int64)
    return bounds[bounds <= frames] if n_sub > 0 else np.zeros(1, dtype=np.int64)


def kweighted_subblock_energy(samples: np.ndarray, sample_rate: int) -> tuple[np.ndarray, np.ndarray]:
    """Per-channel sum of squared K-weighted samples for each 100 ms sub-block.

    Returns (energy[n_sub, channels], bounds[n_sub + 1]).
    """
    frames, channels = samples.shape
    sos = k_weighting_sos(sample_rate)
    bounds = subblock_bounds(frames, sample_rate)
    n_sub = len(bounds) - 1
    energy = np.zeros((max(n_sub, 0), channels), dtype=np.float64)
    if n_sub <= 0:
        return energy, bounds
    # cumulative energy at every sub-block boundary, computed chunk by chunk
    zi = np.zeros((sos.shape[0], 2, channels), dtype=np.float64)
    cum_at_bounds = np.zeros((n_sub + 1, channels), dtype=np.float64)
    running = np.zeros(channels, dtype=np.float64)
    end = int(bounds[-1])
    b_idx = 1
    for start in range(0, end, CHUNK_FRAMES):
        stop = min(start + CHUNK_FRAMES, end)
        y, zi = signal.sosfilt(sos, samples[start:stop], axis=0, zi=zi)
        sq = y * y
        csum = np.cumsum(sq, axis=0)
        while b_idx <= n_sub and bounds[b_idx] <= stop:
            local = int(bounds[b_idx]) - start
            cum_at_bounds[b_idx] = running + (csum[local - 1] if local > 0 else 0.0)
            b_idx += 1
        running = running + csum[-1]
    energy = np.diff(cum_at_bounds, axis=0)
    return energy, bounds


def _loudness_from_power(power: np.ndarray) -> np.ndarray:
    with np.errstate(divide="ignore"):
        return LOUDNESS_OFFSET + 10.0 * np.log10(power)


def _window_power(energy: np.ndarray, bounds: np.ndarray, weights: np.ndarray, n: int) -> np.ndarray:
    """Weighted mean-square power of sliding windows of `n` sub-blocks (hop 1)."""
    n_sub = energy.shape[0]
    if n_sub < n:
        return np.zeros(0)
    weighted = energy @ weights  # sum over channels with weights
    c = np.concatenate([[0.0], np.cumsum(weighted)])
    sums = c[n:] - c[:-n]
    lengths = (bounds[n:] - bounds[:-n]).astype(np.float64)
    return sums / lengths


@dataclass
class LoudnessResult:
    integrated_lufs: float | None
    loudness_range_lu: float | None
    max_momentary_lufs: float | None
    max_short_term_lufs: float | None
    momentary_lufs: np.ndarray  # one value per 100 ms, starting at t = 0.4 s
    short_term_lufs: np.ndarray  # one value per 100 ms, starting at t = 3.0 s
    gated_block_count: int


def integrated_from_block_power(block_power: np.ndarray) -> tuple[float | None, int]:
    """Two-stage gated integrated loudness from 400 ms block powers."""
    if block_power.size == 0:
        return None, 0
    block_l = _loudness_from_power(block_power)
    abs_mask = block_l > ABSOLUTE_GATE_LUFS
    if not np.any(abs_mask):
        return None, 0
    rel_gate = float(_loudness_from_power(np.mean(block_power[abs_mask]))) + RELATIVE_GATE_LU
    mask = abs_mask & (block_l > rel_gate)
    if not np.any(mask):
        return None, 0
    return float(_loudness_from_power(np.mean(block_power[mask]))), int(mask.sum())


def loudness_range(short_term_power: np.ndarray) -> float | None:
    """EBU Tech 3342 loudness range from short-term (3 s) powers."""
    if short_term_power.size == 0:
        return None
    st_l = _loudness_from_power(short_term_power)
    abs_mask = st_l > ABSOLUTE_GATE_LUFS
    if not np.any(abs_mask):
        return None
    rel_gate = float(_loudness_from_power(np.mean(short_term_power[abs_mask]))) + LRA_RELATIVE_GATE_LU
    vals = np.sort(st_l[abs_mask & (st_l > rel_gate)])
    if vals.size == 0:
        return None
    n = vals.size
    lo = vals[int(round((n - 1) * 0.10))]
    hi = vals[int(round((n - 1) * 0.95))]
    return float(hi - lo)


def measure_loudness(samples: np.ndarray, sample_rate: int) -> LoudnessResult:
    energy, bounds = kweighted_subblock_energy(samples, sample_rate)
    weights = channel_weights(samples.shape[1])
    momentary_p = _window_power(energy, bounds, weights, 4)
    short_p = _window_power(energy, bounds, weights, 30)
    integrated, gated = integrated_from_block_power(momentary_p)
    momentary = _loudness_from_power(momentary_p) if momentary_p.size else np.zeros(0)
    short = _loudness_from_power(short_p) if short_p.size else np.zeros(0)
    finite_m = momentary[np.isfinite(momentary)]
    finite_s = short[np.isfinite(short)]
    return LoudnessResult(
        integrated_lufs=integrated,
        loudness_range_lu=loudness_range(short_p),
        max_momentary_lufs=float(finite_m.max()) if finite_m.size else None,
        max_short_term_lufs=float(finite_s.max()) if finite_s.size else None,
        momentary_lufs=momentary,
        short_term_lufs=short,
        gated_block_count=gated,
    )
