"""Reference comparison: a mix against a commercial reference, from their analysis reports.

Both spectra are normalised to their own integrated loudness and aligned on
the bulk of the spectrum, so the comparison shows tonal balance, not level: a
reference that is simply 6 dB louder compares as identical in tone. Everything here is derived from the two
measured reports; nothing is estimated from genre or taste.
"""
from __future__ import annotations

import numpy as np

REGIONS: list[tuple[str, str, float, float]] = [
    ("sub", "Sub", 20.0, 60.0),
    ("bass", "Bass", 60.0, 250.0),
    ("low_mid", "Low mids", 250.0, 500.0),
    ("mid", "Mids", 500.0, 2000.0),
    ("high_mid", "Upper mids", 2000.0, 6000.0),
    ("high", "Highs", 6000.0, 12000.0),
    ("air", "Air", 12000.0, 20000.0),
]

# a difference smaller than this is within what two good masters of the same style differ by
NOTICEABLE_DB = 1.5
# where a correction would go for each region (type, frequency)
_EQ_FOR_REGION = {
    "sub": ("low_shelf", 60.0), "bass": ("peaking_eq", 110.0), "low_mid": ("peaking_eq", 350.0),
    "mid": ("peaking_eq", 1000.0), "high_mid": ("peaking_eq", 3500.0), "high": ("peaking_eq", 8500.0),
    "air": ("high_shelf", 12000.0),
}
_Q_FOR_REGION = {"bass": 0.9, "low_mid": 1.4, "mid": 0.7, "high_mid": 0.8, "high": 1.0}


def _arr(values) -> np.ndarray:
    return np.array([np.nan if v is None else v for v in values], dtype=float)


def _power_db(levels_db: np.ndarray) -> float | None:
    v = levels_db[np.isfinite(levels_db)]
    if v.size == 0:
        return None
    return float(10.0 * np.log10(np.sum(10.0 ** (v / 10.0))))


def _top_cutoff_hz(centers: np.ndarray, levels: np.ndarray) -> float:
    """Highest band that is still real content: lossy encoders cut the top
    octave, which shows as a cliff more than 30 dB below the 2-8 kHz level."""
    ref_band = (centers >= 2000) & (centers <= 8000) & np.isfinite(levels)
    if not ref_band.any():
        return float(centers[-1])
    floor = np.nanmedian(levels[ref_band]) - 30.0
    ok = np.where(np.isfinite(levels) & (levels >= floor))[0]
    if not ok.size or ok[-1] == len(centers) - 1:
        return float(centers[-1])  # content all the way up
    # a cliff: stay a third of an octave below it, out of the encoder's roll-off
    return float(centers[ok[-1]]) / 2 ** (1 / 3)


def _pct(series, q):
    v = _arr(series or [])
    v = v[np.isfinite(v) & (v > -70)]
    return float(np.percentile(v, q)) if v.size else None


def compare(mix: dict, ref: dict, *, match_amount: float = 0.5, max_eq_db: float = 4.0) -> dict:
    """Compares two analysis reports. Raises ValueError if they cannot be compared."""
    lm, lr = mix["loudness"]["integrated_lufs"], ref["loudness"]["integrated_lufs"]
    if lm is None or lr is None:
        raise ValueError("Both files need a measurable integrated loudness.")
    cm = _arr(mix["spectrum"]["band_centers_hz"])
    cr = _arr(ref["spectrum"]["band_centers_hz"])
    n = min(len(cm), len(cr))
    if n == 0 or not np.allclose(cm[:n], cr[:n], rtol=1e-3):
        raise ValueError("The two reports use different band layouts.")
    c = cm[:n]
    # loudness-normalised band levels
    am = _arr(mix["spectrum"]["band_levels_dbfs"][:n]) - lm
    ar = _arr(ref["spectrum"]["band_levels_dbfs"][:n]) - lr
    top = min(_top_cutoff_hz(c, am), _top_cutoff_hz(c, ar), 20000.0)
    valid = (c >= 20.0) & (c <= top) & np.isfinite(am) & np.isfinite(ar)
    # Loudness weighting favours the upper mids, so a brighter mix measures louder and, matched on
    # loudness alone, every other region would look quieter. Align instead on the bulk of the
    # spectrum: the median band difference between 50 Hz and 10 kHz.
    bulk = valid & (c >= 50.0) & (c <= 10000.0)
    offset = float(np.median(am[bulk] - ar[bulk])) if bulk.any() else 0.0
    am = am - offset
    diff = np.where(valid, am - ar, np.nan)
    # 1/2-octave smoothing (3 neighbouring 1/6-octave bands, in power) for the curve
    smooth = np.full(n, np.nan)
    for i in range(n):
        if not valid[i]:
            continue
        sl = slice(max(0, i - 1), min(n, i + 2))
        ok = valid[sl]
        smooth[i] = (_power_db(am[sl][ok]) or 0) - (_power_db(ar[sl][ok]) or 0)

    sm = mix["spectrum"].get("side_band_levels_dbfs")
    sr_ = ref["spectrum"].get("side_band_levels_dbfs")
    side_m = _arr(sm[:n]) - lm if sm else None
    side_r = _arr(sr_[:n]) - lr if sr_ else None

    regions = []
    for key, label, lo, hi in REGIONS:
        sel = valid & (c >= lo) & (c < hi)
        if not sel.any() or top < min(hi, 16000.0):
            regions.append({"key": key, "label": label, "range_hz": [lo, hi], "measured": False,
                            "reason": "above the band limit of one of the files" if top < min(hi, 16000.0) else "no content"})
            continue
        pm, pr = _power_db(am[sel]), _power_db(ar[sel])
        d = pm - pr
        width = None
        if side_m is not None and side_r is not None:
            # side level relative to the region's own level: positive = wider than the reference
            wm = (_power_db(side_m[sel]) or -120) - pm
            wr = (_power_db(side_r[sel]) or -120) - pr
            width = {"mix_side_db": round(wm, 2), "ref_side_db": round(wr, 2), "difference_db": round(wm - wr, 2)}
        verdict = ("more than the reference" if d >= NOTICEABLE_DB else
                   "less than the reference" if d <= -NOTICEABLE_DB else "close to the reference")
        regions.append({"key": key, "label": label, "range_hz": [lo, hi], "measured": True,
                        "mix_db": round(pm, 2), "ref_db": round(pr, 2), "difference_db": round(d, 2),
                        "noticeable": bool(abs(d) >= NOTICEABLE_DB), "verdict": verdict, "width": width})

    # suggested EQ toward the reference: half of each noticeable difference by default, limited
    chain = []
    for r in regions:
        if not r["measured"] or abs(r["difference_db"]) < 1.0:
            continue
        typ, f = _EQ_FOR_REGION[r["key"]]
        if f > top:
            continue
        g = float(np.clip(-r["difference_db"] * match_amount, -max_eq_db, max_eq_db))
        g = round(g * 2) / 2  # 0.5 dB steps
        if g == 0:
            continue
        params = {"freq_hz": f, "gain_db": g}
        if typ == "peaking_eq":
            params["q"] = _Q_FOR_REGION[r["key"]]
        chain.append({"type": typ, "params": params, "bypass": False, "source": f"reference:{r['key']}"})

    def stereo(rep, k):
        s = rep.get("stereo") or {}
        return s.get(k)

    def row(label, unit, vm, vr, digits=2):
        return {"label": label, "unit": unit, "mix": None if vm is None else round(vm, digits),
                "ref": None if vr is None else round(vr, digits),
                "difference": None if vm is None or vr is None else round(vm - vr, digits)}

    tsm, tsr = mix["timeseries"].get("short_term_lufs"), ref["timeseries"].get("short_term_lufs")
    metrics = {
        "loudness": [
            row("Integrated loudness", "LUFS", lm, lr, 1),
            row("True peak", "dBTP", mix["peaks"]["true_peak_dbtp"], ref["peaks"]["true_peak_dbtp"]),
            row("Max short-term loudness", "LUFS", mix["loudness"]["max_short_term_lufs"], ref["loudness"]["max_short_term_lufs"], 1),
        ],
        "dynamics": [
            row("Loudness range", "LU", mix["loudness"]["loudness_range_lu"], ref["loudness"]["loudness_range_lu"], 1),
            row("Peak to loudness (PLR)", "dB", mix["dynamics"]["plr_db"], ref["dynamics"]["plr_db"], 1),
            row("Crest factor", "dB", mix["levels"]["crest_factor_db"], ref["levels"]["crest_factor_db"], 1),
            row("Quiet parts (short-term, 10th percentile)", "LU below loudness",
                None if _pct(tsm, 10) is None else _pct(tsm, 10) - lm,
                None if _pct(tsr, 10) is None else _pct(tsr, 10) - lr, 1),
        ],
        "stereo": [
            row("L/R correlation", "", stereo(mix, "correlation"), stereo(ref, "correlation"), 2),
            row("Low-end correlation (below 150 Hz)", "", stereo(mix, "low_band_correlation"), stereo(ref, "low_band_correlation"), 2),
            row("Side to mid", "dB", stereo(mix, "side_to_mid_db"), stereo(ref, "side_to_mid_db"), 1),
        ],
    }

    notes = []
    gap = lr - lm
    if abs(gap) >= 1.0:
        notes.append(f"The reference is {abs(gap):.1f} LU {'louder' if gap > 0 else 'quieter'}. The tonal comparison "
                     f"is level-matched; to match its loudness, master to about {lr:.1f} LUFS.")
    if top < 15000:
        notes.append(f"Above {top / 1000:.1f} kHz one file has no content (typical of MP3 or AAC), so that range "
                     f"is left out of the comparison.")
    plr_m, plr_r = mix["dynamics"]["plr_db"], ref["dynamics"]["plr_db"]
    if plr_m is not None and plr_r is not None and plr_m - plr_r >= 3:
        notes.append(f"Your mix has {plr_m - plr_r:.1f} dB more peak-to-loudness than the reference: it is more "
                     f"dynamic, so reaching the same loudness will take more limiting.")
    lbm, lbr = stereo(mix, "low_band_correlation"), stereo(ref, "low_band_correlation")
    if lbm is not None and lbr is not None and lbr - lbm >= 0.2:
        notes.append("The reference's low end is more mono than yours. A mono-bass module would bring it closer.")

    return {
        "band_centers_hz": [round(float(v), 1) for v in c],
        "difference_db": [None if not np.isfinite(v) else round(float(v), 2) for v in diff],
        "difference_smoothed_db": [None if not np.isfinite(v) else round(float(v), 2) for v in smooth],
        "compared_up_to_hz": round(top, 1),
        "regions": regions,
        "metrics": metrics,
        "loudness_gap_lu": round(gap, 2),
        "notes": notes,
        "suggested_chain": chain,
        "suggested_target_lufs": round(float(np.clip(lr, -30.0, -5.0)), 1),
        "match_amount": match_amount,
        "alignment_offset_db": round(offset, 2),
        "method": "Both spectra normalised to their integrated loudness, then aligned on the median band "
                  "difference between 50 Hz and 10 kHz so one region that differs does not shift the others; "
                  "1/6-octave band powers compared and summed per region. Differences under 1.5 dB count as close.",
    }
