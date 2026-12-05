"""Clipping, silence and peak-event detection."""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

CLIP_THRESHOLD_DBFS = -0.01
CLIP_MIN_RUN = 3
SILENCE_THRESHOLD_DBFS = -60.0
SILENCE_MIN_SECONDS = 0.5
MAX_EVENTS = 50


@dataclass
class ClipEvent:
    channel: int
    start_seconds: float
    length_samples: int


@dataclass
class ClippingResult:
    threshold_dbfs: float
    min_run_samples: int
    event_count: int
    clipped_samples: int
    events: list[ClipEvent] = field(default_factory=list)  # first MAX_EVENTS


def _runs(mask: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    d = np.diff(np.concatenate([[0], mask.view(np.int8), [0]]))
    starts = np.flatnonzero(d == 1)
    ends = np.flatnonzero(d == -1)
    return starts, ends - starts


def detect_clipping(samples: np.ndarray, sample_rate: int) -> ClippingResult:
    thr = 10.0 ** (CLIP_THRESHOLD_DBFS / 20.0)
    events: list[ClipEvent] = []
    count = 0
    clipped = 0
    for ch in range(samples.shape[1]):
        starts, lengths = _runs(np.abs(samples[:, ch]) >= thr)
        keep = lengths >= CLIP_MIN_RUN
        count += int(keep.sum())
        clipped += int(lengths[keep].sum())
        for s, n in zip(starts[keep], lengths[keep]):
            events.append(ClipEvent(ch, float(s / sample_rate), int(n)))
    events.sort(key=lambda e: (e.start_seconds, e.channel))
    return ClippingResult(CLIP_THRESHOLD_DBFS, CLIP_MIN_RUN, count, clipped, events[:MAX_EVENTS])


@dataclass
class SilenceSegment:
    start_seconds: float
    end_seconds: float


@dataclass
class SilenceResult:
    threshold_dbfs: float
    min_seconds: float
    leading_seconds: float
    trailing_seconds: float
    internal: list[SilenceSegment]
    is_digital_silence: bool


def detect_silence(subblock_power: np.ndarray, bounds: np.ndarray, sample_rate: int, frames: int,
                   sample_peak: float) -> SilenceResult:
    if subblock_power.shape[0] == 0:
        return SilenceResult(SILENCE_THRESHOLD_DBFS, SILENCE_MIN_SECONDS, 0.0, 0.0, [], sample_peak == 0)
    loudest = subblock_power.max(axis=1)
    silent = loudest < 10.0 ** (SILENCE_THRESHOLD_DBFS / 10.0)
    t = bounds / sample_rate
    starts, lengths = _runs(silent)
    min_blocks = int(round(SILENCE_MIN_SECONDS * 10))
    leading = trailing = 0.0
    internal: list[SilenceSegment] = []
    n = silent.size
    for s, ln in zip(starts, lengths):
        e = s + ln
        if s == 0:
            leading = float(t[e]) if e < n else frames / sample_rate
        if e == n:
            trailing = frames / sample_rate - float(t[s])
        if s != 0 and e != n and ln >= min_blocks:
            internal.append(SilenceSegment(float(t[s]), float(t[e])))
    if leading < SILENCE_MIN_SECONDS:
        leading = 0.0 if not (silent.all()) else leading
    if trailing < SILENCE_MIN_SECONDS:
        trailing = 0.0 if not (silent.all()) else trailing
    return SilenceResult(
        SILENCE_THRESHOLD_DBFS, SILENCE_MIN_SECONDS, leading, trailing, internal[:MAX_EVENTS], sample_peak == 0
    )


def top_peak_events(block_tp: np.ndarray, count: int = 10, min_separation_s: float = 1.0) -> list[dict]:
    """Loudest true-peak moments, at least `min_separation_s` apart."""
    order = np.argsort(-block_tp, kind="stable")
    sep = int(round(min_separation_s * 10))
    chosen: list[int] = []
    for i in order:
        if block_tp[i] <= 0:
            break
        if all(abs(int(i) - j) >= sep for j in chosen):
            chosen.append(int(i))
            if len(chosen) == count:
                break
    return [
        {"time_seconds": round(i / 10.0, 1), "true_peak_dbtp": round(float(20 * np.log10(block_tp[i])), 2)}
        for i in sorted(chosen)
    ]
