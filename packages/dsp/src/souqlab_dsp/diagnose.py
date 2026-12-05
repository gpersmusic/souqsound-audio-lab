"""Mix Doctor: rule-based diagnosis of a mix from measured values.

Every recommendation carries the measurement that triggered it, the threshold
it was compared with, and (where one exists) a correction expressed as a chain
module the user can apply, adjust or dismiss. Tonal rules compare the mix with
its own smoothed spectral trend, not with a genre curve: a 250 Hz bump is
reported as "x dB above this track's own trend at 250 Hz".

Diagnosis does not invent problems it cannot measure. Masking between
instruments needs separate files; see `masking()`.
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import asdict, dataclass

import numpy as np
from scipy import signal

from . import DSP_VERSION
from .process.filters import apply_sos_zero_phase, butter_sos
from .spectrum import welch_psd

DIAGNOSIS_VERSION = 1


@dataclass(frozen=True)
class DiagnosisSettings:
    trend_min_hz: float = 35.0
    boom_db: float = 4.0
    mud_db: float = 3.0
    boxy_db: float = 3.0
    harsh_db: float = 3.0
    dull_db: float = -4.5
    rumble_share_db: float = -25.0
    resonance_prominence_db: float = 8.0
    sibilance_events_per_minute: float = 8.0
    sibilance_excess_db: float = 8.0
    low_band_correlation: float = 0.5
    dc_offset_dbfs: float = -60.0
    over_compressed_plr_db: float = 8.0
    over_compressed_lra_lu: float = 4.0

    def hash(self) -> str:
        payload = json.dumps({"dsp_version": DSP_VERSION, "v": DIAGNOSIS_VERSION, **asdict(self)}, sort_keys=True)
        return hashlib.sha256(payload.encode()).hexdigest()[:16]


# region name, low Hz, high Hz, settings attr, title, explanation, Q for the cut
TONAL_REGIONS = [
    ("boom", 50.0, 120.0, "boom_db", "Boomy low end",
     "The low bass sits well above the rest of the spectrum. On big systems it booms; on small speakers it eats "
     "headroom without being heard.", 1.0),
    ("mud", 150.0, 450.0, "mud_db", "Muddy low mids",
     "Energy builds up in the low mids, where many instruments overlap. It makes a mix sound thick and unclear.", 1.2),
    ("boxy", 450.0, 1000.0, "boxy_db", "Boxy midrange",
     "A bump in the lower midrange gives a hollow, boxy or honky tone.", 1.4),
    ("harsh", 2000.0, 5000.0, "harsh_db", "Harsh upper mids",
     "The ear is most sensitive here; a build-up sounds harsh and gets tiring at higher volume.", 1.5),
]


def _rec(issue, severity, title, explanation, recommendation, *, freq=None, measured=None, threshold=None,
         unit=None, parameter=None, correction=None, times=None):
    r = {"issue_type": issue, "severity": severity, "title": title, "explanation": explanation,
         "recommendation": recommendation, "freq_low_hz": freq[0] if freq else None,
         "freq_high_hz": freq[1] if freq else None, "parameter": parameter,
         "measured_value": None if measured is None else round(float(measured), 2),
         "threshold_value": None if threshold is None else round(float(threshold), 2),
         "unit": unit, "suggested_correction": correction}
    if times:
        r["times_seconds"] = times
    return r


def _round_freq(f: float) -> float:
    if f < 100:
        return float(round(f))
    if f < 1000:
        return float(round(f / 5) * 5)
    return float(round(f / 50) * 50)


# ------------------------------------------------------------------ trend
def bandwidth_limit_hz(centers: np.ndarray, levels: np.ndarray) -> float:
    """Highest band that still carries real content. Lossy files are often
    cut off at 16 kHz; above that, tonal rules would see a fake roll-off."""
    ref_mask = (centers >= 1000) & (centers <= 4000) & np.isfinite(levels)
    if not ref_mask.any():
        return float(centers[-1])
    ref = np.median(levels[ref_mask])
    ok = np.where(np.isfinite(levels) & (levels > ref - 40.0))[0]
    if ok.size == 0:
        return float(centers[-1])
    top = int(ok.max())
    # a cliff: more than 20 dB lost within half an octave above `top`
    return float(centers[top])


def spectral_trend(centers: np.ndarray, levels: np.ndarray, f_lo: float, f_hi: float) -> np.ndarray:
    """Robust quadratic fit of level (dB) against log2(frequency), Tukey
    bisquare weights. Broad curvature (a big low end, a natural top-end roll
    off) goes into the trend; bumps of an octave or so stay out of it."""
    x = np.log2(centers / 1000.0)
    use = (centers >= f_lo) & (centers <= f_hi) & np.isfinite(levels)
    trend = np.full(centers.shape, np.nan)
    if use.sum() < 8:
        return trend
    xs, ys = x[use], levels[use]
    w = np.ones_like(xs)
    coef = np.polyfit(xs, ys, 2)
    for _ in range(6):
        coef = np.polyfit(xs, ys, 2, w=np.sqrt(w))
        r = ys - np.polyval(coef, xs)
        s = np.median(np.abs(r)) / 0.6745 or 1.0
        u = r / (4.685 * s)
        w = np.where(np.abs(u) < 1, (1 - u**2) ** 2, 0.0)
        if w.sum() < 6:
            break
    trend[use] = np.polyval(coef, x[use])
    return trend


def _smooth3(d: np.ndarray) -> np.ndarray:
    out = np.full_like(d, np.nan)
    for i in range(1, len(d) - 1):
        win = d[i - 1:i + 2]
        if np.all(np.isfinite(win)):
            out[i] = win.mean()
    return out


# -------------------------------------------------------------- sibilance
def _sibilance(x: np.ndarray, sr: int, s: DiagnosisSettings, f_limit: float) -> tuple[dict | None, dict]:
    if sr < 22050 or f_limit < 9000:
        return None, {"measured": False, "reason": "No usable content above 9 kHz."}
    mid = x.mean(axis=1)
    hop = int(sr * 0.005)
    band = apply_sos_zero_phase(mid[:, None], signal.butter(4, [5000, 9000], "bandpass", fs=sr, output="sos"))[:, 0]
    n = band.size // hop
    if n < 400:
        return None, {"measured": False, "reason": "Too short to judge sibilance."}
    fr = band[: n * hop].reshape(n, hop)
    lvl = 10 * np.log10(np.mean(fr**2, axis=1) + 1e-20)
    # running median over 1 s as the local background
    k = 201
    bg = signal.medfilt(lvl, k)
    excess = lvl - bg
    hot = (excess > s.sibilance_excess_db) & (lvl > -60)
    # merge into events (gaps < 30 ms), keep 20-400 ms long
    events = []
    i = 0
    while i < n:
        if hot[i]:
            j = i
            gap = 0
            while j + 1 < n and (hot[j + 1] or gap < 6):
                j += 1
                gap = 0 if hot[j] else gap + 1
            while j > i and not hot[j]:
                j -= 1
            if 4 <= (j - i + 1) <= 80:
                events.append((i, j))
            i = j + 1
        else:
            i += 1
    minutes = n * hop / sr / 60.0
    rate = len(events) / minutes if minutes > 0 else 0.0
    med_excess = float(np.median([excess[a:b + 1].max() for a, b in events])) if events else 0.0
    info = {"measured": True, "events": len(events), "events_per_minute": round(rate, 1),
            "median_excess_db": round(med_excess, 1)}
    if rate < s.sibilance_events_per_minute:
        return None, info
    # pick the de-esser frequency from the events' average spectrum
    nfft = 2048
    spec = np.zeros(nfft // 2 + 1)
    for a, b in events[:400]:
        seg = mid[a * hop:(b + 1) * hop]
        if seg.size >= 64:
            spec += np.abs(np.fft.rfft(seg * np.hanning(seg.size), nfft)) ** 2
    f = np.fft.rfftfreq(nfft, 1 / sr)
    rng = (f >= 4500) & (f <= 10000)
    peak_f = float(f[rng][np.argmax(spec[rng])]) if spec[rng].sum() > 0 else 6500.0
    ds_freq = float(np.clip(_round_freq(peak_f / 1.4), 4000, 9000))
    hp = apply_sos_zero_phase(x, butter_sos("highpass", ds_freq, 4, sr))
    pk = np.abs(hp).max(axis=1)
    frame_pk = 20 * np.log10(pk[: n * hop].reshape(n, hop).max(axis=1) + 1e-12)
    in_event = np.zeros(n, bool)
    for a, b in events:
        in_event[a:b + 1] = True
    ev_peak = float(np.median([frame_pk[a:b + 1].max() for a, b in events]))
    quiet = frame_pk[~in_event & (frame_pk > -90)]
    floor = float(np.percentile(quiet, 90)) if quiet.size else ev_peak - 12
    thr = float(np.clip(max(floor + 1.0, ev_peak - 12.0), -60, -1))
    times = [round(a * hop / sr, 2) for a, _ in events[:10]]
    sev = "medium" if rate >= 2 * s.sibilance_events_per_minute else "low"
    rec = _rec(
        "sibilance", sev, "Sharp high-frequency bursts",
        f"{len(events)} short bursts in the 5-9 kHz range ({rate:.0f} per minute), on average "
        f"{med_excess:.1f} dB above their surroundings. These are usually sibilant 's' and 't' sounds or "
        "very bright hi-hats; they sound piercing, especially on earbuds.",
        f"A de-esser from {ds_freq:.0f} Hz that only acts on the bursts. Listen to the preview: if hi-hats "
        "lose their snap, raise the threshold.",
        freq=(ds_freq, 10000.0), measured=med_excess, threshold=s.sibilance_excess_db,
        unit="dB above surroundings", parameter="sibilance_excess",
        correction={"type": "deesser", "params": {"freq_hz": ds_freq, "threshold_db": round(thr, 1),
                                                    "ratio": 6.0, "max_reduction_db": 12.0}},
        times=times,
    )
    return rec, {**info, "freq_hz": ds_freq, "threshold_db": round(thr, 1)}


# ------------------------------------------------------------- resonances
def _resonances(freqs: np.ndarray, psd: np.ndarray, s: DiagnosisSettings, f_limit: float) -> list[dict]:
    logp = 10 * np.log10(psd + 1e-30)

    def smooth(frac: float) -> np.ndarray:
        cs = np.concatenate([[0.0], np.cumsum(psd)])
        lo = np.searchsorted(freqs, freqs * 2 ** (-0.5 / frac))
        hi = np.searchsorted(freqs, freqs * 2 ** (0.5 / frac), side="right")
        cnt = np.maximum(hi - lo, 1)
        return 10 * np.log10((cs[hi] - cs[lo]) / cnt + 1e-30)

    fine, broad = smooth(24), smooth(3)
    prom = fine - broad
    rng = (freqs >= 150) & (freqs <= min(8000.0, f_limit / 1.2))
    idx = np.where(rng)[0]
    peaks, props = signal.find_peaks(prom[idx], height=s.resonance_prominence_db, distance=max(1, len(idx) // 200))
    out = []
    order = np.argsort(props["peak_heights"])[::-1][:3]
    for o in order:
        i = idx[peaks[o]]
        f0 = float(freqs[i])
        p = float(prom[i])
        # -3 dB width of the fine peak for the cut's Q
        half = fine[i] - 3
        lo = i
        while lo > 0 and fine[lo] > half:
            lo -= 1
        hi = i
        while hi < len(fine) - 1 and fine[hi] > half:
            hi += 1
        bw = max(freqs[hi] - freqs[lo], 1e-6)
        q = float(np.clip(round(f0 / bw, 1), 3.0, 12.0))
        f0r = _round_freq(f0)
        out.append(_rec(
            "resonance", "low", f"Narrow peak at {f0r:.0f} Hz",
            f"The long-term spectrum has a narrow peak at {f0r:.0f} Hz, {p:.1f} dB above its surroundings. It can be "
            "a room or instrument resonance, or a note held through most of the track (for example the root of a "
            "bass line).", "If it rings or sounds harsh, a narrow cut helps. If it is the track's key note, leave it.",
            freq=(f0r / 2 ** (1 / 12), f0r * 2 ** (1 / 12)), measured=p, threshold=s.resonance_prominence_db,
            unit="dB", parameter="peak_prominence",
            correction={"type": "peaking_eq", "params": {"freq_hz": f0r, "gain_db": -round(min(p * 0.5, 6.0), 1), "q": q}},
        ))
    return out


# ------------------------------------------------------------------ main
def diagnose(report: dict, samples: np.ndarray | None, sample_rate: int,
             settings: DiagnosisSettings | None = None) -> dict:
    s = settings or DiagnosisSettings()
    recs: list[dict] = []
    sp = report["spectrum"]
    centers = np.array(sp["band_centers_hz"], dtype=float)
    levels = np.array([np.nan if v is None else v for v in sp["band_levels_dbfs"]], dtype=float)
    f_limit = bandwidth_limit_hz(centers, levels)
    trend_hi = min(f_limit / 1.25, 16000.0)
    trend = spectral_trend(centers, levels, s.trend_min_hz, trend_hi)
    dev = levels - trend
    dev_s = _smooth3(dev)
    notes: list[str] = []
    if f_limit < 15000:
        notes.append(f"Content stops near {f_limit:.0f} Hz (typical of MP3/AAC); nothing above that was judged.")

    for name, lo, hi, attr, title, expl, q in TONAL_REGIONS:
        if hi > trend_hi:
            continue
        thr = getattr(s, attr)
        m = (centers >= lo) & (centers <= hi) & np.isfinite(dev_s)
        if not m.any():
            continue
        i = np.where(m)[0][np.argmax(dev_s[m])]
        d = float(dev_s[i])
        if d < thr:
            continue
        f0 = _round_freq(centers[i])
        sev = "medium" if d >= thr + 2 else "low"
        cut = -round(min(d * 0.7, 6.0), 1)
        recs.append(_rec(
            name, sev, title, f"{expl} Around {f0:.0f} Hz the mix is {d:.1f} dB above its own spectral trend.",
            f"A wide cut of {cut} dB at {f0:.0f} Hz brings it back towards the trend. Cut gently and listen; the "
            "aim is clarity, not a flat line.",
            freq=(float(lo), float(hi)), measured=d, threshold=thr, unit="dB above trend", parameter=f"{name}_excess",
            correction={"type": "peaking_eq", "params": {"freq_hz": f0, "gain_db": cut, "q": q}},
        ))

    # missing air (only when the file really has content up there). Compared
    # with the 1-6 kHz slope extended upwards, so a natural roll-off is fine.
    if f_limit >= 15000:
        ref = (centers >= 1000) & (centers <= 6000) & np.isfinite(levels)
        top = (centers >= 8000) & (centers <= 12500) & np.isfinite(levels)
        if ref.sum() >= 6 and top.any():
            coef = np.polyfit(np.log2(centers[ref]), levels[ref], 1)
            d = float(np.mean(levels[top] - np.polyval(coef, np.log2(centers[top]))))
            if d <= s.dull_db:
                boost = round(min(-d * 0.5, 3.0), 1)
                recs.append(_rec(
                    "dull", "low", "Dull top end",
                    f"Between 8 and 12.5 kHz the mix is {-d:.1f} dB below where its 1-6 kHz slope points, so it "
                    "can sound dull or distant next to commercial releases.",
                    f"A gentle high shelf of +{boost} dB from 10 kHz adds air. Check the sibilance first.",
                    freq=(8000.0, 12500.0), measured=d, threshold=s.dull_db, unit="dB vs slope",
                    parameter="air_deficit",
                    correction={"type": "high_shelf", "params": {"freq_hz": 10000.0, "gain_db": boost}},
                ))

    extra: dict = {}
    if samples is not None and samples.shape[0] > sample_rate:
        mid = samples.mean(axis=1)
        nper = 1 << 15 if sample_rate <= 48000 else 1 << 16
        nper = min(nper, 1 << int(np.floor(np.log2(mid.size))))
        freqs, psd, _ = welch_psd(mid, sample_rate, nper)
        total = float(np.sum(psd[(freqs >= 1) & (freqs <= 20000)]))
        sub = float(np.sum(psd[(freqs >= 1) & (freqs < 20)]))
        share = 10 * np.log10(sub / total) if sub > 0 and total > 0 else -120.0
        extra["infrasonic_share_db"] = round(share, 1)
        if share > s.rumble_share_db:
            recs.append(_rec(
                "rumble", "medium" if share > s.rumble_share_db + 10 else "low", "Inaudible sub-bass rumble",
                f"Content below 20 Hz makes up {share:.1f} dB of the total energy. Nobody hears it, but it uses "
                "headroom and makes limiters and compressors work harder.",
                "A 20 Hz high-pass filter removes it without touching audible bass.",
                freq=(1.0, 20.0), measured=share, threshold=s.rumble_share_db, unit="dB of total",
                parameter="infrasonic_share",
                correction={"type": "highpass", "params": {"freq_hz": 20.0, "order": 4}},
            ))
        recs.extend(_resonances(freqs, psd, s, f_limit))
        sib, sib_info = _sibilance(samples, sample_rate, s, f_limit)
        extra["sibilance"] = sib_info
        if sib:
            recs.append(sib)

    st = report.get("stereo")
    if st and st.get("low_band_correlation") is not None and st["low_band_correlation"] < s.low_band_correlation:
        c = st["low_band_correlation"]
        recs.append(_rec(
            "wide_low_end", "high" if c < 0 else "medium", "Low end is not centred",
            f"Below 150 Hz the left and right channels correlate at {c:.2f}. Bass that is wide or out of phase "
            "loses power in mono, on phones and in clubs.",
            "Mono the bass below 120 Hz. Stereo width above that is kept.",
            freq=(20.0, 150.0), measured=c, threshold=s.low_band_correlation, unit="correlation",
            parameter="low_band_correlation",
            correction={"type": "bass_mono", "params": {"freq_hz": 120.0, "amount": 1.0}},
        ))
    if st and st.get("negative_correlation_share") is not None and st["negative_correlation_share"] > 0.05:
        recs.append(_rec(
            "phase", "high", "Out-of-phase passages",
            f"For {st['negative_correlation_share'] * 100:.1f} % of the track the channels are negatively correlated. "
            "In mono those parts get quieter or disappear.",
            "This is usually one track (a widener, a stereo synth, a flipped mic). Fix it on that track in the "
            "session; a global correction would also narrow everything else.",
            measured=st["negative_correlation_share"] * 100, threshold=5.0, unit="% of track",
            parameter="negative_correlation_share",
        ))
    lv = report["levels"]
    if any(v is not None and v > s.dc_offset_dbfs for v in lv["dc_offset_dbfs"]):
        worst = max(v for v in lv["dc_offset_dbfs"] if v is not None)
        recs.append(_rec(
            "dc_offset", "medium", "DC offset", "A constant offset shifts the waveform off centre and wastes headroom.",
            "Remove it with a 5 Hz high-pass.", measured=worst, threshold=s.dc_offset_dbfs, unit="dBFS",
            parameter="dc_offset", correction={"type": "dc_remove", "params": {}},
        ))
    clip = report["defects"]["clipping"]
    if clip["event_count"] > 0:
        recs.append(_rec(
            "clipping", "high", "Clipping in the mix",
            f"{clip['event_count']} clipped runs were found. Clipping is distortion baked into the file; no EQ or "
            "limiter can take it out.", "Export the mix again with the master fader lower (peaks around -6 dBFS).",
            measured=clip["event_count"], threshold=0, unit="events", parameter="clipping",
            times=[e["start_seconds"] for e in clip["events"][:10]],
        ))
    dyn = report["dynamics"]
    ld = report["loudness"]
    if (dyn.get("plr_db") is not None and dyn["plr_db"] < s.over_compressed_plr_db
            and ld.get("loudness_range_lu") is not None and ld["loudness_range_lu"] < s.over_compressed_lra_lu):
        recs.append(_rec(
            "over_compression", "medium", "Mix is already heavily limited",
            f"Peaks are only {dyn['plr_db']:.1f} dB above the average loudness and the loudness range is "
            f"{ld['loudness_range_lu']:.1f} LU. The mix has little punch left for mastering to work with.",
            "Take limiting off the mix bus before mastering. Lost transients cannot be restored afterwards.",
            measured=dyn["plr_db"], threshold=s.over_compressed_plr_db, unit="dB PLR", parameter="plr",
        ))

    order = {"high": 0, "medium": 1, "low": 2, "info": 3}
    recs.sort(key=lambda r: (order[r["severity"]], r["issue_type"]))
    for i, r in enumerate(recs):
        r["key"] = f"{r['issue_type']}-{i}"
    return {
        "version": DIAGNOSIS_VERSION,
        "settings_hash": s.hash(),
        "settings": asdict(s),
        "bandwidth_limit_hz": round(f_limit, 1),
        "notes": notes,
        "recommendations": recs,
        "spectrum_trend": {
            "band_centers_hz": [round(float(c), 1) for c in centers],
            "trend_dbfs": [None if not np.isfinite(v) else round(float(v), 2) for v in trend],
            "deviation_db": [None if not np.isfinite(v) else round(float(v), 2) for v in dev_s],
        },
        "measurements": extra,
    }


# --------------------------------------------------------------- chains
CHAIN_ORDER = ["dc_remove", "highpass", "peaking_eq", "low_shelf", "high_shelf", "deesser", "bass_mono"]


def correction_chain(recommendations: list[dict]) -> list[dict]:
    """Turns recommendations into an ordered chain (filters, EQ, de-esser,
    stereo). Recommendations without a correction are skipped."""
    mods = []
    for r in recommendations:
        c = r.get("suggested_correction")
        if not c:
            continue
        mods.append({"type": c["type"], "params": dict(c["params"]), "bypass": False,
                     "source": str(r.get("id") or r.get("key") or "")[:64]})

    def key(m):
        return (CHAIN_ORDER.index(m["type"]) if m["type"] in CHAIN_ORDER else 99, m["params"].get("freq_hz", 0))

    return sorted(mods, key=key)


# -------------------------------------------------------------- masking
def masking(report_a: dict, report_b: dict, *, min_level_below_peak_db: float = 12.0,
            max_level_gap_db: float = 4.0) -> dict:
    """Frequency overlap between two separately uploaded parts (for example a
    beat and a vocal, or a kick and a bass). A band counts as contested when
    both parts are within `min_level_below_peak_db` of their own loudest band
    and within `max_level_gap_db` of each other."""
    ca = np.array(report_a["spectrum"]["band_centers_hz"], float)
    cb = np.array(report_b["spectrum"]["band_centers_hz"], float)
    n = min(len(ca), len(cb))
    if n == 0 or not np.allclose(ca[:n], cb[:n], rtol=1e-3):
        raise ValueError("The two reports use different band layouts.")
    la = np.array([np.nan if v is None else v for v in report_a["spectrum"]["band_levels_dbfs"][:n]])
    lb = np.array([np.nan if v is None else v for v in report_b["spectrum"]["band_levels_dbfs"][:n]])
    c = ca[:n]
    audible = (c >= 30) & (c <= 16000)
    pa, pb = np.nanmax(la[audible]), np.nanmax(lb[audible])
    strong = audible & (la >= pa - min_level_below_peak_db) & (lb >= pb - min_level_below_peak_db)
    contested = strong & (np.abs(la - lb) <= max_level_gap_db)
    regions = []
    i = 0
    while i < n:
        if contested[i]:
            j = i
            while j + 1 < n and contested[j + 1]:
                j += 1
            seg = slice(i, j + 1)
            peak = i + int(np.nanargmax(la[seg] + lb[seg]))
            regions.append({"freq_low_hz": round(float(c[i] / 2 ** (1 / 12)), 1),
                            "freq_high_hz": round(float(c[j] * 2 ** (1 / 12)), 1),
                            "centre_hz": _round_freq(float(c[peak])),
                            "level_a_dbfs": round(float(la[peak]), 1), "level_b_dbfs": round(float(lb[peak]), 1)})
            i = j + 1
        else:
            i += 1
    return {"band_centers_hz": [round(float(v), 1) for v in c], "contested": [bool(v) for v in contested],
            "regions": regions,
            "rule": f"both parts within {min_level_below_peak_db} dB of their loudest band and within "
                    f"{max_level_gap_db} dB of each other"}
