"""Mastering: a processing chain, then loudness targeting through a true-peak limiter.

The mix is first brought to a fixed working level (-18 LUFS integrated) so that
the thresholds in a profile mean the same thing for every song. The chain runs
(EQ, glue compression, width, mono bass...), then the gain into the final
limiter is searched until the *limited* output measures the target integrated
loudness. Every number in the report is measured on the actual output, never
predicted: integrated loudness (BS.1770-4), true peak (4x oversampled) and the
gain reduction the limiter really applied.
"""
from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass, field

import numpy as np

from . import DSP_VERSION
from .loudness import measure_loudness
from .process.chain import ChainError, normalize_chain, render_chain
from .process.dynamics import limiter

WORKING_LUFS = -18.0
TARGET_RANGE = (-30.0, -5.0)
CEILING_RANGE = (-6.0, 0.0)
MAX_LOUDNESS_GAIN_DB = 36.0


class MasterError(Exception):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _comp(threshold_db, ratio, attack_ms=30.0, release_ms=200.0, knee_db=6.0):
    return {"type": "compressor", "params": {"threshold_db": threshold_db, "ratio": ratio, "attack_ms": attack_ms,
                                              "release_ms": release_ms, "knee_db": knee_db, "makeup_db": 0.0,
                                              "mix": 1.0}}


def _shelf(kind, freq_hz, gain_db):
    return {"type": kind, "params": {"freq_hz": freq_hz, "gain_db": gain_db}}


_HP = {"type": "highpass", "params": {"freq_hz": 25.0, "order": 2}}
_DC = {"type": "dc_remove", "params": {}}

# Starting points, not rules: every value can be changed before mastering.
# Loudness targets follow common practice for each style; streaming services
# turn louder masters down (Spotify, YouTube, Tidal and Amazon around -14 LUFS,
# Apple Music around -16), so a louder master only sounds denser, not louder.
PROFILES: dict[str, dict] = {
    "streaming": {
        "name": "Streaming, balanced", "genre": "Any",
        "target_lufs": -14.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 120.0,
        "note": "Matches the level most streaming services play at, so nothing is turned down and the dynamics stay intact.",
        "chain": [_DC, _HP, _comp(-14.0, 1.5)],
    },
    "pop": {
        "name": "Pop", "genre": "Pop",
        "target_lufs": -11.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 80.0,
        "note": "Dense and bright, with a little air on top.",
        "chain": [_DC, _HP, _comp(-16.0, 2.0, 20.0, 150.0), _shelf("high_shelf", 10000.0, 1.0)],
    },
    "boom-bap": {
        "name": "Hip-hop / Boom bap", "genre": "Hip-hop",
        "target_lufs": -10.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 80.0,
        "note": "Punchy drums with room to breathe; the low end is centred.",
        "chain": [_DC, _HP, {"type": "bass_mono", "params": {"freq_hz": 100.0, "amount": 1.0}},
                  _comp(-15.0, 2.0, 30.0, 150.0)],
    },
    "trap": {
        "name": "Trap", "genre": "Trap",
        "target_lufs": -9.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 60.0,
        "note": "Loud, with the 808 kept mono so it hits the same on phones, cars and clubs.",
        "chain": [_DC, _HP, {"type": "bass_mono", "params": {"freq_hz": 120.0, "amount": 1.0}},
                  _comp(-16.0, 2.0, 30.0, 100.0)],
    },
    "modern-rap": {
        "name": "Modern rap", "genre": "Rap",
        "target_lufs": -9.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 60.0,
        "note": "Loud and forward, with a centred low end so the kick and 808 stay solid on any system.",
        "chain": [_DC, _HP, {"type": "bass_mono", "params": {"freq_hz": 120.0, "amount": 1.0}},
                  _comp(-16.0, 2.0, 30.0, 120.0), _shelf("low_shelf", 80.0, 0.5)],
    },
    "drill": {
        "name": "Drill", "genre": "Drill",
        "target_lufs": -9.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 50.0,
        "note": "Tight and aggressive: fast compression, mono sliding 808.",
        "chain": [_DC, _HP, {"type": "bass_mono", "params": {"freq_hz": 120.0, "amount": 1.0}},
                  _comp(-16.0, 2.0, 20.0, 100.0)],
    },
    "rnb": {
        "name": "R&B", "genre": "R&B",
        "target_lufs": -11.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 120.0,
        "note": "Smooth and warm, keeping the vocal dynamics.",
        "chain": [_DC, _HP, _comp(-16.0, 1.8, 30.0, 200.0), _shelf("high_shelf", 10000.0, 0.5)],
    },
    "electronic": {
        "name": "Electronic / Club", "genre": "Electronic",
        "target_lufs": -8.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 50.0,
        "note": "Very loud for club play. Expect the limiter to work hard: check the gain reduction below.",
        "chain": [_DC, _HP, {"type": "bass_mono", "params": {"freq_hz": 150.0, "amount": 1.0}},
                  _comp(-16.0, 2.5, 10.0, 100.0)],
    },
    "rock": {
        "name": "Rock", "genre": "Rock",
        "target_lufs": -10.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 80.0,
        "note": "Glued and forward, keeping the snare's punch.",
        "chain": [_DC, _HP, _comp(-15.0, 2.0, 30.0, 150.0)],
    },
    "arabic-pop": {
        "name": "Arabic pop / Raï / Chaabi", "genre": "Arabic pop",
        "target_lufs": -10.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 80.0,
        "note": "Present vocals and percussion at a competitive level, without squashing the darbuka transients.",
        "chain": [_DC, _HP, _comp(-15.0, 1.8, 25.0, 150.0), _shelf("high_shelf", 9000.0, 0.5)],
    },
    "acoustic": {
        "name": "Acoustic / Jazz / Classical", "genre": "Acoustic",
        "target_lufs": -16.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 150.0,
        "note": "Keeps the natural dynamics. The limiter should barely touch it.",
        "chain": [_DC, _HP, _comp(-12.0, 1.3, 40.0, 300.0)],
    },
    "loud": {
        "name": "Loud master", "genre": "Any",
        "target_lufs": -8.0, "ceiling_dbtp": -1.0, "limiter_release_ms": 50.0,
        "note": "As loud as it gets with this chain. Check the gain reduction and compare level-matched before choosing it.",
        "chain": [_DC, _HP, _comp(-16.0, 2.5, 10.0, 100.0)],
    },
}


@dataclass(frozen=True)
class MasterSettings:
    target_lufs: float = -14.0
    ceiling_dbtp: float = -1.0
    chain: list = field(default_factory=list)
    limiter_release_ms: float = 80.0
    limiter_lookahead_ms: float = 1.5
    tolerance_lu: float = 0.1
    max_iterations: int = 10


def profile_catalog() -> list[dict]:
    return [{"slug": k, **{kk: vv for kk, vv in v.items()}} for k, v in PROFILES.items()]


def normalize_settings(target_lufs, ceiling_dbtp, chain, limiter_release_ms=80.0) -> MasterSettings:
    """Validates user settings. The final limiter belongs to the mastering stage,
    so a chain may not contain one."""
    for name, v, (lo, hi) in (("Target loudness", target_lufs, TARGET_RANGE),
                              ("True-peak ceiling", ceiling_dbtp, CEILING_RANGE),
                              ("Limiter release", limiter_release_ms, (5.0, 1000.0))):
        if isinstance(v, bool) or not isinstance(v, (int, float)) or not np.isfinite(v) or not lo <= v <= hi:
            raise ChainError(f"{name} must be between {lo:g} and {hi:g}.")
    clean = normalize_chain(chain)
    if any(m["type"] == "limiter" for m in clean):
        raise ChainError("The final limiter is part of mastering: remove the limiter from the chain.")
    return MasterSettings(target_lufs=float(target_lufs), ceiling_dbtp=float(ceiling_dbtp), chain=clean,
                          limiter_release_ms=float(limiter_release_ms))


def settings_hash(s: MasterSettings) -> str:
    core = {"dsp_version": DSP_VERSION, "target_lufs": s.target_lufs, "ceiling_dbtp": s.ceiling_dbtp,
            "limiter_release_ms": s.limiter_release_ms, "limiter_lookahead_ms": s.limiter_lookahead_ms,
            "chain": [{"type": m["type"], "params": m["params"], "bypass": m["bypass"]} for m in s.chain]}
    return hashlib.sha256(json.dumps(core, sort_keys=True).encode()).hexdigest()[:16]


def _lufs(y: np.ndarray, sr: int) -> float | None:
    return measure_loudness(y, sr).integrated_lufs


def master(x: np.ndarray, sr: int, s: MasterSettings, progress=None) -> tuple[np.ndarray, dict]:
    """Returns the master (float64) and a report of what was measured."""
    x = np.asarray(x, dtype=np.float64)
    in_lufs = _lufs(x, sr)
    if in_lufs is None:
        raise MasterError("too_quiet", "The file is too quiet to measure its loudness (below the -70 LUFS gate).")
    stage_db = WORKING_LUFS - in_lufs
    pre, infos = render_chain(x * 10.0 ** (stage_db / 20.0), sr, s.chain)
    pre_lufs = _lufs(pre, sr)
    if pre_lufs is None:
        raise MasterError("too_quiet", "The chain left the audio too quiet to measure.")

    lim_kw = dict(ceiling_dbtp=s.ceiling_dbtp, release_ms=s.limiter_release_ms, lookahead_ms=s.limiter_lookahead_ms)
    tries: list[dict] = []

    def run(gain_db: float):
        y, info = limiter(pre * 10.0 ** (gain_db / 20.0), sr, **lim_kw)
        out = _lufs(y, sr)
        tries.append({"gain_db": round(gain_db, 4), "lufs": None if out is None else round(out, 4)})
        if progress:
            progress(len(tries))
        return y, info, (out if out is not None else -np.inf)

    # Loudness after limiting rises monotonically with the input gain, but the
    # limiter takes some of it away, so the first guess is a little short.
    lo_g, hi_g = -40.0, MAX_LOUDNESS_GAIN_DB
    g = float(np.clip(s.target_lufs - pre_lufs, lo_g, hi_g))
    best = None
    below = above = None  # (gain, error) brackets
    prev = None
    for _ in range(s.max_iterations):
        y, info, out = run(g)
        e = out - s.target_lufs
        if best is None or abs(e) < abs(best[3]):
            best = (y, info, g, e, out)
        if abs(e) <= s.tolerance_lu:
            break
        if e < 0:
            below = (g, e) if below is None or g > below[0] else below
        else:
            above = (g, e) if above is None or g < above[0] else above
        if below and above:  # regula falsi inside the bracket
            (g0, e0), (g1, e1) = below, above
            nxt = g0 - e0 * (g1 - g0) / (e1 - e0)
        elif prev is not None and prev[1] != e:  # secant
            nxt = g - e * (g - prev[0]) / (e - prev[1])
        else:
            nxt = g - e * (1.3 if e < 0 else 1.0)
        prev = (g, e)
        nxt = float(np.clip(nxt, lo_g, hi_g))
        if below:
            nxt = max(nxt, below[0])
        if above:
            nxt = min(nxt, above[0])
        if abs(nxt - g) < 1e-4:
            break
        g = nxt

    y, info, g, e, out = best
    lm = measure_loudness(y, sr)
    tp = info["output_true_peak_dbtp"]
    reached = abs(e) <= s.tolerance_lu
    warnings = []
    if not reached:
        warnings.append(f"The target of {s.target_lufs:g} LUFS could not be reached exactly: the master measures "
                        f"{out:.1f} LUFS.")
    if info["max_gain_reduction_db"] > 10.0 or info["mean_gain_reduction_db"] > 2.0:
        warnings.append(f"The limiter reduces peaks by up to {info['max_gain_reduction_db']:.1f} dB "
                        f"({info['mean_gain_reduction_db']:.1f} dB on average): transients will be flattened. "
                        f"A lower target keeps more punch.")
    if s.target_lufs > -14.0:
        warnings.append("Streaming services turn masters louder than about -14 LUFS down, so this one will be "
                        "played quieter than it was mastered.")
    tp_ok = tp is not None and tp <= s.ceiling_dbtp
    return y, {
        "dsp_version": DSP_VERSION,
        "settings_hash": settings_hash(s),
        "input_lufs": in_lufs,
        "working_level_gain_db": stage_db,
        "chain_lufs": pre_lufs,
        "modules": infos,
        "loudness_gain_db": g,
        "iterations": tries,
        "target_lufs": s.target_lufs,
        "achieved_lufs": lm.integrated_lufs,
        "loudness_range_lu": lm.loudness_range_lu,
        "max_short_term_lufs": lm.max_short_term_lufs,
        "ceiling_dbtp": s.ceiling_dbtp,
        "true_peak_dbtp": tp,  # the higher of the BS.1770 meter and a stricter 8x estimate
        "true_peak_bs1770_dbtp": info["bs1770_true_peak_dbtp"],
        "limiter": {k: info[k] for k in ("max_gain_reduction_db", "mean_gain_reduction_db", "share_over_1db", "passes")},
        "checks": {"target_reached": reached, "true_peak_under_ceiling": tp_ok,
                   "finite": bool(np.isfinite(y).all()), "same_length": y.shape == x.shape},
        "passed": bool(reached and tp_ok and np.isfinite(y).all() and y.shape == x.shape),
        "warnings": warnings,
    }
