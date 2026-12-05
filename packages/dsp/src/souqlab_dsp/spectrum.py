"""Long-term average spectrum (Welch) computed in a streaming fashion.

`welch_psd` matches scipy.signal.welch(window='hann', nperseg=N,
noverlap=N//2, detrend=False, scaling='density', average='mean') exactly, but
never materialises all segments at once.

Band levels are reported as the power inside each band relative to digital
full scale (dBFS), so a full-scale 1 kHz sine reads about -3 dBFS in the band
containing 1 kHz and a band with no energy reads None.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np
from scipy import signal

SEGMENTS_PER_BATCH = 128

TONAL_BANDS: list[tuple[str, float, float]] = [
    ("sub", 20.0, 60.0),
    ("bass", 60.0, 250.0),
    ("low_mid", 250.0, 500.0),
    ("mid", 500.0, 2000.0),
    ("high_mid", 2000.0, 4000.0),
    ("presence", 4000.0, 6000.0),
    ("air", 6000.0, 20000.0),
]


def segment_length(sample_rate: int) -> int:
    """32768 points at 44.1/48 kHz (~1.5 Hz bins, so a sine stays inside a
    1/6-octave band down to ~60 Hz), scaled with sample rate."""
    n = 32768
    while sample_rate / n > 1.5 * 1.0001 and n < (1 << 18):
        n *= 2
    return n


def welch_psd(x: np.ndarray, sample_rate: int, nperseg: int) -> tuple[np.ndarray, np.ndarray, int]:
    """One-sided PSD of a 1-D signal. Returns (freqs, psd, n_segments)."""
    x = np.asarray(x, dtype=np.float64)
    win = signal.get_window("hann", nperseg)
    step = nperseg // 2
    scale = 1.0 / (sample_rate * np.sum(win * win))
    n_seg = 0 if x.size < nperseg else 1 + (x.size - nperseg) // step
    acc = np.zeros(nperseg // 2 + 1)
    for b in range(0, n_seg, SEGMENTS_PER_BATCH):
        idx = np.arange(b, min(b + SEGMENTS_PER_BATCH, n_seg)) * step
        segs = np.lib.stride_tricks.sliding_window_view(x, nperseg)[idx] * win
        spec = np.fft.rfft(segs, axis=1)
        acc += np.sum(spec.real**2 + spec.imag**2, axis=0)
    freqs = np.fft.rfftfreq(nperseg, 1.0 / sample_rate)
    if n_seg == 0:
        return freqs, acc, 0
    psd = acc / n_seg * scale
    if nperseg % 2 == 0:
        psd[1:-1] *= 2.0
    else:
        psd[1:] *= 2.0
    return freqs, psd, n_seg


def band_power(freqs: np.ndarray, psd: np.ndarray, f_lo: float, f_hi: float) -> float:
    """Mean-square power between f_lo and f_hi, integrating the PSD."""
    df = freqs[1] - freqs[0]
    # each bin covers [f - df/2, f + df/2]; weight bins by their overlap with the band
    lo_edge = freqs - df / 2.0
    hi_edge = freqs + df / 2.0
    overlap = np.clip(np.minimum(hi_edge, f_hi) - np.maximum(lo_edge, f_lo), 0.0, None)
    return float(np.sum(psd * overlap))


def fractional_octave_centers(fraction: int, f_min: float, f_max: float) -> np.ndarray:
    k_min = int(np.ceil(fraction * np.log2(f_min / 1000.0)))
    k_max = int(np.floor(fraction * np.log2(f_max / 1000.0)))
    return 1000.0 * 2.0 ** (np.arange(k_min, k_max + 1) / fraction)


def _db(p: float) -> float | None:
    return float(10.0 * np.log10(p)) if p > 0 else None


@dataclass
class SpectrumResult:
    nperseg: int
    resolution_hz: float
    segments: int
    band_centers_hz: list[float]
    band_levels_dbfs: list[float | None]  # 1/6-octave, average of channels
    side_band_levels_dbfs: list[float | None] | None
    tonal_balance: dict  # name -> {range_hz, level_dbfs, share_db}
    spectral_centroid_hz: float | None
    freqs: np.ndarray
    psd_mean: np.ndarray


def measure_spectrum(samples: np.ndarray, sample_rate: int) -> SpectrumResult:
    frames, channels = samples.shape
    nperseg = min(segment_length(sample_rate), 1 << int(np.floor(np.log2(max(frames, 2)))))
    psds = []
    for ch in range(channels):
        freqs, p, n_seg = welch_psd(samples[:, ch], sample_rate, nperseg)
        psds.append(p)
    psd_mean = np.mean(psds, axis=0)
    side_psd = None
    if channels == 2:
        _, side_psd, _ = welch_psd((samples[:, 0] - samples[:, 1]) * 0.5, sample_rate, nperseg)

    nyq = sample_rate / 2.0
    centers = fractional_octave_centers(6, 20.0, min(20000.0, nyq / 2 ** (1 / 12)))
    half = 2.0 ** (1.0 / 12.0)
    levels = [_db(band_power(freqs, psd_mean, c / half, c * half)) for c in centers]
    side_levels = (
        [_db(band_power(freqs, side_psd, c / half, c * half)) for c in centers] if side_psd is not None else None
    )
    total = band_power(freqs, psd_mean, 20.0, min(20000.0, nyq))
    tonal = {}
    for name, lo, hi in TONAL_BANDS:
        if lo >= nyq:
            continue
        p = band_power(freqs, psd_mean, lo, min(hi, nyq))
        tonal[name] = {
            "range_hz": [lo, min(hi, nyq)],
            "level_dbfs": _db(p),
            "share_db": (_db(p / total) if total > 0 and p > 0 else None),
        }
    audible = (freqs >= 20.0) & (freqs <= min(20000.0, nyq))
    w = psd_mean[audible]
    centroid = float(np.sum(freqs[audible] * w) / np.sum(w)) if np.sum(w) > 0 else None
    return SpectrumResult(
        nperseg=nperseg,
        resolution_hz=float(sample_rate / nperseg),
        segments=n_seg,
        band_centers_hz=[float(c) for c in centers],
        band_levels_dbfs=levels,
        side_band_levels_dbfs=side_levels,
        tonal_balance=tonal,
        spectral_centroid_hz=centroid,
        freqs=freqs,
        psd_mean=psd_mean,
    )
