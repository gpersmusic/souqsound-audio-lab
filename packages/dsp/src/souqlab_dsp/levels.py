"""Sample-domain level measurements: peak, RMS, crest factor, DC offset.

RMS convention: unweighted, relative to digital full scale where a full-scale
square wave reads 0 dBFS (so a full-scale sine reads -3.01 dBFS RMS).
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from .blocks import iter_subblock_groups, reduce_subblocks

CHUNK_FRAMES = 1 << 20


def db_power(p: float) -> float | None:
    return float(10.0 * np.log10(p)) if p > 0 else None


def db_amp(a: float) -> float | None:
    return float(20.0 * np.log10(a)) if a > 0 else None


@dataclass
class LevelsResult:
    sample_peak_dbfs: float | None
    sample_peak_per_channel_dbfs: list[float | None]
    rms_dbfs: float | None
    rms_per_channel_dbfs: list[float | None]
    crest_factor_db: float | None
    crest_factor_per_channel_db: list[float | None]
    dc_offset: list[float]  # linear mean per channel
    dc_offset_dbfs: list[float | None]
    subblock_power: np.ndarray  # (n_sub, channels) mean square per 100 ms
    full_scale_sample_count: int


def measure_levels(samples: np.ndarray, bounds: np.ndarray) -> LevelsResult:
    frames, channels = samples.shape
    peak = np.zeros(channels)
    sumsq = np.zeros(channels)
    total = np.zeros(channels)
    fs_count = 0
    for s in range(0, frames, CHUNK_FRAMES):
        c = samples[s : s + CHUNK_FRAMES]
        peak = np.maximum(peak, np.abs(c).max(axis=0))
        sumsq += np.einsum("ij,ij->j", c, c)
        total += c.sum(axis=0)
        fs_count += int(np.count_nonzero(np.abs(c) >= 1.0))
    ms = sumsq / frames
    mean = total / frames
    n_sub = max(len(bounds) - 1, 0)
    sub_power = np.zeros((n_sub, channels))
    for g0, g1 in iter_subblock_groups(bounds):
        seg = samples[bounds[g0] : bounds[g1]]
        sums = reduce_subblocks(seg * seg, bounds, g0, g1)
        lengths = np.diff(bounds[g0 : g1 + 1]).astype(np.float64)[:, None]
        sub_power[g0:g1] = sums / lengths
    overall_ms = float(ms.mean())
    overall_peak = float(peak.max())
    rms_db = db_power(overall_ms)
    peak_db = db_amp(overall_peak)
    crest = (peak_db - rms_db) if (peak_db is not None and rms_db is not None) else None
    per_rms = [db_power(float(v)) for v in ms]
    per_peak = [db_amp(float(v)) for v in peak]
    per_crest = [
        (p - r) if (p is not None and r is not None) else None for p, r in zip(per_peak, per_rms)
    ]
    return LevelsResult(
        sample_peak_dbfs=peak_db,
        sample_peak_per_channel_dbfs=per_peak,
        rms_dbfs=rms_db,
        rms_per_channel_dbfs=per_rms,
        crest_factor_db=crest,
        crest_factor_per_channel_db=per_crest,
        dc_offset=[float(v) for v in mean],
        dc_offset_dbfs=[db_amp(abs(float(v))) for v in mean],
        subblock_power=sub_power,
        full_scale_sample_count=fs_count,
    )
