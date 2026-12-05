"""Processing chains: a validated, ordered list of modules.

A chain is JSON: [{"type": "peaking_eq", "params": {...}, "bypass": false,
"id": "optional", "source": "optional recommendation id"}, ...]. Parameters
are checked against fixed ranges before anything runs; unknown types or
parameters are rejected rather than ignored.
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass
from typing import Callable

import numpy as np

from .. import DSP_VERSION
from . import dynamics, stereo_fx
from .filters import apply_sos, butter_sos, peaking_sos, shelf_sos


class ChainError(ValueError):
    pass


@dataclass(frozen=True)
class P:
    lo: float
    hi: float
    default: float
    unit: str = ""
    label: str = ""
    integer: bool = False


def _gain(x, sr, *, gain_db):
    return x * 10.0 ** (gain_db / 20.0), {}


def _dc_remove(x, sr):
    return apply_sos(x, butter_sos("highpass", 5.0, 1, sr)), {}


def _highpass(x, sr, *, freq_hz, order):
    return apply_sos(x, butter_sos("highpass", freq_hz, int(order), sr)), {}


def _lowpass(x, sr, *, freq_hz, order):
    return apply_sos(x, butter_sos("lowpass", freq_hz, int(order), sr)), {}


def _peaking(x, sr, *, freq_hz, gain_db, q):
    if gain_db == 0:
        return x.copy(), {}
    return apply_sos(x, peaking_sos(freq_hz, gain_db, q, sr)), {}


def _low_shelf(x, sr, *, freq_hz, gain_db):
    if gain_db == 0:
        return x.copy(), {}
    return apply_sos(x, shelf_sos("low", freq_hz, gain_db, sr)), {}


def _high_shelf(x, sr, *, freq_hz, gain_db):
    if gain_db == 0:
        return x.copy(), {}
    return apply_sos(x, shelf_sos("high", freq_hz, gain_db, sr)), {}


FREQ = dict(unit="Hz", label="Frequency")
MODULE_TYPES: dict[str, tuple[str, dict[str, P], Callable]] = {
    "gain": ("Gain", {"gain_db": P(-24, 24, 0, "dB", "Gain")}, _gain),
    "dc_remove": ("DC offset removal (5 Hz high-pass)", {}, _dc_remove),
    "highpass": ("High-pass filter", {"freq_hz": P(10, 500, 30, **FREQ),
                                       "order": P(1, 8, 4, "", "Order (6 dB/oct each)", True)}, _highpass),
    "lowpass": ("Low-pass filter", {"freq_hz": P(1000, 22000, 18000, **FREQ),
                                     "order": P(1, 8, 4, "", "Order (6 dB/oct each)", True)}, _lowpass),
    "peaking_eq": ("Bell EQ", {"freq_hz": P(20, 20000, 1000, **FREQ), "gain_db": P(-18, 18, 0, "dB", "Gain"),
                               "q": P(0.1, 18, 1.0, "", "Q")}, _peaking),
    "low_shelf": ("Low shelf", {"freq_hz": P(20, 2000, 100, **FREQ), "gain_db": P(-18, 18, 0, "dB", "Gain")}, _low_shelf),
    "high_shelf": ("High shelf", {"freq_hz": P(1000, 20000, 10000, **FREQ), "gain_db": P(-18, 18, 0, "dB", "Gain")}, _high_shelf),
    "compressor": ("Compressor", {
        "threshold_db": P(-60, 0, -18, "dBFS", "Threshold"), "ratio": P(1, 20, 2, ":1", "Ratio"),
        "attack_ms": P(0.1, 200, 10, "ms", "Attack"), "release_ms": P(5, 2000, 150, "ms", "Release"),
        "knee_db": P(0, 24, 6, "dB", "Knee"), "makeup_db": P(-12, 24, 0, "dB", "Make-up gain"),
        "mix": P(0, 1, 1, "", "Dry/wet")}, dynamics.compressor),
    "deesser": ("De-esser", {
        "freq_hz": P(3000, 12000, 6000, **FREQ), "threshold_db": P(-60, 0, -30, "dBFS", "Threshold"),
        "ratio": P(1, 20, 4, ":1", "Ratio"), "max_reduction_db": P(0, 24, 10, "dB", "Max reduction")}, dynamics.deesser),
    "bass_mono": ("Mono bass", {"freq_hz": P(40, 300, 120, **FREQ), "amount": P(0, 1, 1, "", "Amount")}, stereo_fx.bass_mono),
    "stereo_width": ("Stereo width", {"width": P(0, 2, 1, "", "Width")}, stereo_fx.stereo_width),
    "limiter": ("True-peak limiter", {
        "ceiling_dbtp": P(-6, 0, -1, "dBTP", "Ceiling"), "release_ms": P(5, 1000, 80, "ms", "Release"),
        "lookahead_ms": P(0.5, 10, 1.5, "ms", "Look-ahead")}, dynamics.limiter),
}

MAX_MODULES = 24


def module_catalog() -> list[dict]:
    return [
        {"type": t, "label": label,
         "params": {k: {"min": p.lo, "max": p.hi, "default": p.default, "unit": p.unit, "label": p.label,
                        "integer": p.integer} for k, p in params.items()}}
        for t, (label, params, _) in MODULE_TYPES.items()
    ]


def normalize_chain(chain: list) -> list[dict]:
    if not isinstance(chain, list):
        raise ChainError("A chain must be a list of modules.")
    if len(chain) > MAX_MODULES:
        raise ChainError(f"A chain can hold at most {MAX_MODULES} modules.")
    out = []
    for i, m in enumerate(chain):
        if not isinstance(m, dict) or m.get("type") not in MODULE_TYPES:
            raise ChainError(f"Module {i + 1}: unknown type {m.get('type') if isinstance(m, dict) else m!r}.")
        label, spec, _ = MODULE_TYPES[m["type"]]
        params = m.get("params") or {}
        if not isinstance(params, dict):
            raise ChainError(f"Module {i + 1} ({label}): params must be an object.")
        unknown = set(params) - set(spec)
        if unknown:
            raise ChainError(f"Module {i + 1} ({label}): unknown parameter(s) {', '.join(sorted(unknown))}.")
        clean = {}
        for k, p in spec.items():
            v = params.get(k, p.default)
            if isinstance(v, bool) or not isinstance(v, (int, float)) or not np.isfinite(v):
                raise ChainError(f"Module {i + 1} ({label}): {k} must be a number.")
            if not (p.lo <= v <= p.hi):
                raise ChainError(f"Module {i + 1} ({label}): {k} = {v} is outside {p.lo} to {p.hi}.")
            clean[k] = int(round(v)) if p.integer else float(v)
        entry = {"type": m["type"], "params": clean, "bypass": bool(m.get("bypass", False))}
        for opt in ("id", "source"):
            if isinstance(m.get(opt), str) and len(m[opt]) <= 64:
                entry[opt] = m[opt]
        out.append(entry)
    return out


def chain_hash(chain: list[dict]) -> str:
    core = [{"type": m["type"], "params": m["params"], "bypass": m["bypass"]} for m in chain]
    payload = json.dumps({"dsp_version": DSP_VERSION, "chain": core}, sort_keys=True)
    return hashlib.sha256(payload.encode()).hexdigest()[:16]


def render_chain(x: np.ndarray, sr: int, chain: list[dict]) -> tuple[np.ndarray, list[dict]]:
    """Runs a normalised chain. Returns the output and one info dict per module."""
    y = np.asarray(x, dtype=np.float64)
    infos = []
    for m in chain:
        if m["bypass"]:
            infos.append({"type": m["type"], "bypassed": True})
            continue
        _, _, fn = MODULE_TYPES[m["type"]]
        try:
            y, info = fn(y, sr, **m["params"])
        except ValueError as e:  # e.g. a frequency above Nyquist at this sample rate
            raise ChainError(f"{MODULE_TYPES[m['type']][0]}: {e}") from e
        if not np.all(np.isfinite(y)):
            raise ChainError(f"{MODULE_TYPES[m['type']][0]} produced invalid samples.")
        infos.append({"type": m["type"], **info})
    return y, infos
