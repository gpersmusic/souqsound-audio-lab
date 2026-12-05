"""True-peak measurement per ITU-R BS.1770-4 Annex 2.

The signal is oversampled with a linear-phase polyphase FIR (4x below
88.2 kHz, 2x at 88.2/96 kHz, none at 176.4 kHz and above) and the absolute
maximum of the oversampled signal is reported in dBTP.

Processing is chunked with overlap so arbitrarily long files never need a full
oversampled copy in memory. Results are identical to processing in one piece
because each chunk is padded by more than the filter's half-length.
"""

from __future__ import annotations

from dataclasses import dataclass
from functools import lru_cache

import numpy as np
from scipy import signal

CHUNK_FRAMES = 1 << 17
TAPS_PER_PHASE = 48
KAISER_BETA = 8.6


def oversampling_factor(sample_rate: int) -> int:
    if sample_rate < 88_200:
        return 4
    if sample_rate < 176_400:
        return 2
    return 1


@lru_cache(maxsize=8)
def _interpolation_filter(up: int) -> np.ndarray:
    numtaps = TAPS_PER_PHASE * up + 1
    h = signal.firwin(numtaps, 1.0 / up, window=("kaiser", KAISER_BETA))
    return h  # scipy.resample_poly applies the gain of `up` itself


@dataclass
class TruePeakResult:
    oversampling: int
    true_peak_dbtp: float | None  # max over channels; None for digital silence
    true_peak_per_channel_dbtp: list[float | None]
    true_peak_linear_per_channel: list[float]
    # Max absolute oversampled value inside each 100 ms sub-block (max over channels)
    block_true_peak_linear: np.ndarray


def to_db(x: float) -> float | None:
    return float(20.0 * np.log10(x)) if x > 0 else None


def oversample(x: np.ndarray, up: int) -> np.ndarray:
    """Oversample a 1-D or (frames, channels) array. Exposed for tests/processing."""
    if up == 1:
        return np.array(x, dtype=np.float64, copy=True)
    return signal.resample_poly(x, up, 1, axis=0, window=_interpolation_filter(up))


def measure_true_peak(samples: np.ndarray, sample_rate: int, subblock_bounds: np.ndarray) -> TruePeakResult:
    frames, channels = samples.shape
    up = oversampling_factor(sample_rate)
    pad = TAPS_PER_PHASE + 4  # input samples, > half filter length in input domain
    per_ch_max = np.zeros(channels, dtype=np.float64)
    n_sub = max(len(subblock_bounds) - 1, 0)
    block_max = np.zeros(n_sub, dtype=np.float64)

    for start in range(0, frames, CHUNK_FRAMES):
        stop = min(start + CHUNK_FRAMES, frames)
        lo = max(0, start - pad)
        hi = min(frames, stop + pad)
        if up == 1:
            seg = samples[start:stop]
        else:
            ov = signal.resample_poly(samples[lo:hi], up, 1, axis=0, window=_interpolation_filter(up))
            seg = ov[(start - lo) * up : (stop - lo) * up]
        a = np.abs(seg)
        per_ch_max = np.maximum(per_ch_max, a.max(axis=0))
        if n_sub:
            amax = a.max(axis=1)
            # sub-blocks overlapping this chunk
            first = int(np.searchsorted(subblock_bounds, start, side="right")) - 1
            last = int(np.searchsorted(subblock_bounds, stop, side="left"))
            for b in range(max(first, 0), min(last, n_sub)):
                s = max(int(subblock_bounds[b]), start)
                e = min(int(subblock_bounds[b + 1]), stop)
                if e > s:
                    m = amax[(s - start) * up : (e - start) * up].max()
                    if m > block_max[b]:
                        block_max[b] = m

    overall = float(per_ch_max.max()) if channels else 0.0
    return TruePeakResult(
        oversampling=up,
        true_peak_dbtp=to_db(overall),
        true_peak_per_channel_dbtp=[to_db(float(v)) for v in per_ch_max],
        true_peak_linear_per_channel=[float(v) for v in per_ch_max],
        block_true_peak_linear=block_max,
    )


def strict_true_peak(samples: np.ndarray, sample_rate: int) -> float | None:
    """A stricter inter-sample peak estimate than the BS.1770 meter, used as a
    safety check by the limiter.

    The BS.1770 meter's interpolation filter rolls off just below Nyquist, so
    with dense high-frequency content (which limiting creates) it can read about
    0.1 dB under the real reconstructed peak and under other meters. Here the
    signal is oversampled to at least 352.8 kHz with scipy's default
    resample_poly filter, which converges to the band-limited peak."""
    x = np.asarray(samples, dtype=np.float64)
    if x.ndim == 1:
        x = x[:, None]
    up = max(1, int(np.ceil(352_800 / sample_rate)))
    frames = x.shape[0]
    pad = 32  # > half the default filter length (10 input samples)
    peak = 0.0
    for start in range(0, frames, CHUNK_FRAMES):
        stop = min(start + CHUNK_FRAMES, frames)
        lo, hi = max(0, start - pad), min(frames, stop + pad)
        seg = x[lo:hi] if up == 1 else signal.resample_poly(x[lo:hi], up, 1, axis=0)
        seg = seg[(start - lo) * up: (stop - lo) * up]
        if seg.size:
            peak = max(peak, float(np.abs(seg).max()))
    peak = max(peak, float(np.abs(x).max()) if x.size else 0.0)
    return to_db(peak)
