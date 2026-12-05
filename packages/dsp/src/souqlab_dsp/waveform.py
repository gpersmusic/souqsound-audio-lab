"""Waveform peaks for the browser player (WaveSurfer.js `peaks` option).

For each channel the output alternates max, min per bucket, so the player can
draw the true envelope without decoding the audio itself.
"""

from __future__ import annotations

import numpy as np

MAX_BUCKETS = 60_000


def waveform_peaks(samples: np.ndarray, sample_rate: int) -> dict:
    frames, channels = samples.shape
    spp = max(int(sample_rate // 100), int(np.ceil(frames / MAX_BUCKETS)), 1)
    n = int(np.ceil(frames / spp))
    out = []
    for ch in range(channels):
        x = samples[:, ch]
        idx = np.arange(0, frames, spp)
        mx = np.maximum.reduceat(x, idx)
        mn = np.minimum.reduceat(x, idx)
        inter = np.empty(2 * n)
        inter[0::2] = mx
        inter[1::2] = mn
        out.append(np.round(np.clip(inter, -1.0, 1.0), 4).tolist())
    return {
        "version": 1,
        "sample_rate": sample_rate,
        "samples_per_bucket": spp,
        "buckets": n,
        "channels": channels,
        "duration_seconds": frames / sample_rate,
        "data": out,
    }
