"""Full analysis report for one decoded audio buffer.

The report is plain JSON-serialisable data. Every number in it is measured
from the samples; a value that cannot be measured (for example the integrated
loudness of digital silence) is reported as None with a reason, never guessed.
"""

from __future__ import annotations

import hashlib
import json
import math
from dataclasses import asdict, dataclass

import numpy as np

from . import DSP_VERSION
from .audio_io import AudioBuffer
from .defects import detect_clipping, detect_silence, top_peak_events
from .levels import measure_levels
from .loudness import measure_loudness, subblock_bounds
from .spectrum import measure_spectrum
from .stereo import measure_stereo
from .truepeak import measure_true_peak
from .waveform import waveform_peaks

REPORT_SCHEMA_VERSION = 1


@dataclass(frozen=True)
class AnalysisSettings:
    """Thresholds used for findings. Hashed into every report."""

    true_peak_ceiling_dbtp: float = -1.0
    dc_offset_warn_dbfs: float = -60.0
    balance_warn_db: float = 1.5
    negative_correlation_share_warn: float = 0.05
    low_band_correlation_warn: float = 0.5
    mono_fold_down_warn_db: float = -3.0
    long_silence_info_seconds: float = 2.0
    low_plr_info_db: float = 7.0

    def hash(self) -> str:
        payload = json.dumps({"dsp_version": DSP_VERSION, **asdict(self)}, sort_keys=True)
        return hashlib.sha256(payload.encode()).hexdigest()[:16]


def _r(x, nd=2):
    if x is None:
        return None
    if isinstance(x, float) and not math.isfinite(x):
        return None
    return round(float(x), nd)


def _series(arr: np.ndarray, nd=2) -> list:
    return [None if not np.isfinite(v) else round(float(v), nd) for v in arr]


def _finding(code, severity, title, detail, measured=None, threshold=None, unit=None, times=None):
    f = {"code": code, "severity": severity, "title": title, "detail": detail}
    if measured is not None:
        f["measured"] = measured
    if threshold is not None:
        f["threshold"] = threshold
    if unit is not None:
        f["unit"] = unit
    if times:
        f["times_seconds"] = times
    return f


def _findings(report: dict, s: AnalysisSettings) -> list[dict]:
    out: list[dict] = []
    lv, pk, st, df, ld = report["levels"], report["peaks"], report.get("stereo"), report["defects"], report["loudness"]

    clip = df["clipping"]
    if clip["event_count"] > 0:
        out.append(_finding(
            "clipping", "high", "Clipped samples",
            f"{clip['event_count']} runs of {clip['min_run_samples']} or more consecutive samples at full scale "
            f"({clip['clipped_samples']} samples in total). Clipping adds distortion that cannot be removed later.",
            measured=clip["event_count"], unit="events",
            times=[e["start_seconds"] for e in clip["events"][:10]],
        ))
    tp = pk["true_peak_dbtp"]
    if tp is not None and tp > 0.0:
        out.append(_finding(
            "intersample_overs", "high", "Inter-sample peaks above 0 dBTP",
            "The reconstructed waveform exceeds digital full scale, which can distort in converters and "
            "lossy encoders.", measured=tp, threshold=0.0, unit="dBTP",
            times=[p["time_seconds"] for p in pk["loudest_events"] if p["true_peak_dbtp"] > 0][:10],
        ))
    elif tp is not None and tp > s.true_peak_ceiling_dbtp:
        out.append(_finding(
            "true_peak_above_ceiling", "medium", "True peak above the streaming ceiling",
            f"True peak is above {s.true_peak_ceiling_dbtp} dBTP, the usual ceiling for files that will be "
            "encoded to lossy formats.", measured=tp, threshold=s.true_peak_ceiling_dbtp, unit="dBTP",
        ))
    for ch, dc in enumerate(lv["dc_offset_dbfs"]):
        if dc is not None and dc > s.dc_offset_warn_dbfs:
            out.append(_finding(
                "dc_offset", "medium", f"DC offset on channel {ch + 1}",
                "A constant offset wastes headroom and can cause clicks at edits.",
                measured=dc, threshold=s.dc_offset_warn_dbfs, unit="dBFS",
            ))
    if st:
        if st["negative_correlation_share"] is not None and st["negative_correlation_share"] > s.negative_correlation_share_warn:
            out.append(_finding(
                "negative_correlation", "high", "Out-of-phase passages",
                "For part of the track the left and right channels are negatively correlated, so those "
                "passages lose level or cancel on mono playback.",
                measured=round(st["negative_correlation_share"] * 100, 1),
                threshold=round(s.negative_correlation_share_warn * 100, 1), unit="% of track",
            ))
        if st["low_band_correlation"] is not None and st["low_band_correlation"] < s.low_band_correlation_warn:
            out.append(_finding(
                "low_band_width", "medium", "Wide or out-of-phase low end",
                "Below 150 Hz the channels differ substantially. Bass that is not centred translates poorly "
                "to mono systems and club playback.",
                measured=st["low_band_correlation"], threshold=s.low_band_correlation_warn, unit="correlation",
            ))
        if st["mono_fold_down_db"] is not None and st["mono_fold_down_db"] < s.mono_fold_down_warn_db:
            out.append(_finding(
                "mono_loss", "medium", "Level drop in mono",
                "Summing to mono loses more level than uncorrelated stereo would, which points to phase "
                "cancellation.", measured=st["mono_fold_down_db"], threshold=s.mono_fold_down_warn_db, unit="dB",
            ))
        if st["balance_db"] is not None and abs(st["balance_db"]) > s.balance_warn_db:
            side = "left" if st["balance_db"] > 0 else "right"
            out.append(_finding(
                "balance", "low", f"Mix leans {side}",
                "One channel is noticeably louder than the other over the whole track.",
                measured=st["balance_db"], threshold=s.balance_warn_db, unit="dB",
            ))
    sil = df["silence"]
    if sil["leading_seconds"] >= s.long_silence_info_seconds:
        out.append(_finding("leading_silence", "info", "Silence at the start",
                            "The file starts with silence.", measured=_r(sil["leading_seconds"]), unit="s"))
    if sil["trailing_seconds"] >= s.long_silence_info_seconds:
        out.append(_finding("trailing_silence", "info", "Silence at the end",
                            "The file ends with silence.", measured=_r(sil["trailing_seconds"]), unit="s"))
    if sil["internal"]:
        out.append(_finding("internal_silence", "info", "Silent gaps inside the track",
                            f"{len(sil['internal'])} gaps of {sil['min_seconds']} s or more below "
                            f"{sil['threshold_dbfs']} dBFS.", measured=len(sil["internal"]), unit="gaps",
                            times=[g["start_seconds"] for g in sil["internal"][:10]]))
    plr = report["dynamics"]["plr_db"]
    if plr is not None and plr < s.low_plr_info_db:
        out.append(_finding(
            "low_plr", "info", "Very limited peak-to-loudness ratio",
            "Peaks sit close to the average loudness, which usually means heavy limiting or clipping.",
            measured=plr, threshold=s.low_plr_info_db, unit="dB",
        ))
    if ld["integrated_lufs"] is None:
        out.append(_finding("loudness_unmeasurable", "info", "Integrated loudness not measurable",
                            ld["integrated_note"]))
    return out


def analyze(buf: AudioBuffer, settings: AnalysisSettings | None = None, *, include_waveform: bool = True,
            progress=None) -> dict:
    """Analyse a decoded buffer. `progress(stage, fraction)` is called as stages finish."""
    s = settings or AnalysisSettings()
    x = buf.samples
    sr = buf.sample_rate

    def step(name, frac):
        if progress:
            progress(name, frac)

    loud = measure_loudness(x, sr)
    bounds = subblock_bounds(buf.frames, sr)
    step("loudness", 0.3)
    tpr = measure_true_peak(x, sr, bounds)
    step("true_peak", 0.5)
    lv = measure_levels(x, bounds)
    step("levels", 0.6)
    spec = measure_spectrum(x, sr)
    step("spectrum", 0.75)
    ster = measure_stereo(x, sr, bounds)
    step("stereo", 0.85)
    clip = detect_clipping(x, sr)
    sample_peak_lin = 10 ** (lv.sample_peak_dbfs / 20) if lv.sample_peak_dbfs is not None else 0.0
    sil = detect_silence(lv.subblock_power, bounds, sr, buf.frames, sample_peak_lin)
    step("defects", 0.9)

    if loud.integrated_lufs is None:
        if buf.duration_seconds < 0.4:
            note = "The file is shorter than one 400 ms measurement block."
        else:
            note = "All measurement blocks are below the -70 LUFS absolute gate (silence or near-silence)."
    else:
        note = None
    plr = (tpr.true_peak_dbtp - loud.integrated_lufs) if (tpr.true_peak_dbtp is not None and loud.integrated_lufs is not None) else None

    probe = buf.probe
    report = {
        "schema_version": REPORT_SCHEMA_VERSION,
        "dsp_version": DSP_VERSION,
        "settings_hash": s.hash(),
        "settings": asdict(s),
        "file": {
            "format": probe.format if probe else None,
            "codec": probe.codec if probe else None,
            "bit_depth": probe.bit_depth if probe else None,
            "bit_rate": probe.bit_rate if probe else None,
            "sample_rate": sr,
            "channels": buf.channels,
            "frames": buf.frames,
            "duration_seconds": _r(buf.duration_seconds, 4),
        },
        "loudness": {
            "standard": "ITU-R BS.1770-4 / EBU R128 (Tech 3341, 3342)",
            "integrated_lufs": _r(loud.integrated_lufs),
            "integrated_note": note,
            "loudness_range_lu": _r(loud.loudness_range_lu),
            "max_momentary_lufs": _r(loud.max_momentary_lufs),
            "max_short_term_lufs": _r(loud.max_short_term_lufs),
            "gated_blocks": loud.gated_block_count,
        },
        "peaks": {
            "true_peak_dbtp": _r(tpr.true_peak_dbtp),
            "true_peak_per_channel_dbtp": [_r(v) for v in tpr.true_peak_per_channel_dbtp],
            "oversampling": tpr.oversampling,
            "sample_peak_dbfs": _r(lv.sample_peak_dbfs),
            "sample_peak_per_channel_dbfs": [_r(v) for v in lv.sample_peak_per_channel_dbfs],
            "loudest_events": top_peak_events(tpr.block_true_peak_linear),
        },
        "levels": {
            "rms_dbfs": _r(lv.rms_dbfs),
            "rms_convention": "unweighted; full-scale square wave = 0 dBFS",
            "rms_per_channel_dbfs": [_r(v) for v in lv.rms_per_channel_dbfs],
            "crest_factor_db": _r(lv.crest_factor_db),
            "crest_factor_per_channel_db": [_r(v) for v in lv.crest_factor_per_channel_db],
            "dc_offset": [float(f"{v:.3e}") for v in lv.dc_offset],
            "dc_offset_dbfs": [_r(v) for v in lv.dc_offset_dbfs],
        },
        "dynamics": {
            "loudness_range_lu": _r(loud.loudness_range_lu),
            "plr_db": _r(plr),
            "crest_factor_db": _r(lv.crest_factor_db),
        },
        "spectrum": {
            "method": f"Welch, Hann {spec.nperseg} points, 50% overlap, channel-averaged",
            "resolution_hz": _r(spec.resolution_hz, 3),
            "band_resolution": "1/6 octave",
            "band_centers_hz": [_r(v, 1) for v in spec.band_centers_hz],
            "band_levels_dbfs": [_r(v) for v in spec.band_levels_dbfs],
            "side_band_levels_dbfs": [_r(v) for v in spec.side_band_levels_dbfs] if spec.side_band_levels_dbfs else None,
            "tonal_balance": {k: {**v, "level_dbfs": _r(v["level_dbfs"]), "share_db": _r(v["share_db"])}
                              for k, v in spec.tonal_balance.items()},
            "spectral_centroid_hz": _r(spec.spectral_centroid_hz, 1),
        },
        "stereo": None if ster is None else {
            "correlation": _r(ster.correlation, 3),
            "low_band_correlation": _r(ster.low_band_correlation, 3),
            "low_band_hz": 150.0,
            "min_window_correlation": _r(ster.min_window_correlation, 3),
            "negative_correlation_share": _r(ster.negative_correlation_share, 4),
            "balance_db": _r(ster.balance_db),
            "side_to_mid_db": _r(ster.side_to_mid_db),
            "mono_fold_down_db": _r(ster.mono_fold_down_db),
        },
        "defects": {
            "clipping": {
                "threshold_dbfs": clip.threshold_dbfs,
                "min_run_samples": clip.min_run_samples,
                "event_count": clip.event_count,
                "clipped_samples": clip.clipped_samples,
                "events": [{"channel": e.channel + 1, "start_seconds": round(e.start_seconds, 4),
                            "length_samples": e.length_samples} for e in clip.events],
            },
            "silence": {
                "threshold_dbfs": sil.threshold_dbfs,
                "min_seconds": sil.min_seconds,
                "leading_seconds": _r(sil.leading_seconds, 2),
                "trailing_seconds": _r(sil.trailing_seconds, 2),
                "internal": [{"start_seconds": round(g.start_seconds, 2), "end_seconds": round(g.end_seconds, 2)}
                             for g in sil.internal],
                "is_digital_silence": sil.is_digital_silence,
            },
            "full_scale_samples": lv.full_scale_sample_count,
        },
        "timeseries": {
            "hop_seconds": 0.1,
            "momentary_lufs_start_seconds": 0.4,
            "momentary_lufs": _series(loud.momentary_lufs),
            "short_term_lufs_start_seconds": 3.0,
            "short_term_lufs": _series(loud.short_term_lufs),
            "true_peak_dbtp": _series(20 * np.log10(np.maximum(tpr.block_true_peak_linear, 1e-12))),
            "correlation_start_seconds": 0.4,
            "correlation": _series(ster.window_correlation, 3) if ster is not None else None,
        },
    }
    report["findings"] = _findings(report, s)
    report["validation"] = validate_report(report)
    if include_waveform:
        report["_waveform"] = waveform_peaks(x, sr)
    step("done", 1.0)
    return report


def validate_report(report: dict) -> dict:
    """Sanity checks run before a report may be marked successful.

    These are physical consistency checks: if any fails, the analysis is
    treated as failed rather than shown to the user.
    """
    errors: list[str] = []
    pk, lv, ld = report["peaks"], report["levels"], report["loudness"]
    if pk["true_peak_dbtp"] is not None and pk["sample_peak_dbfs"] is not None:
        # true peak can never be meaningfully below the sample peak
        if pk["true_peak_dbtp"] < pk["sample_peak_dbfs"] - 0.05:
            errors.append("true peak below sample peak")
    if lv["rms_dbfs"] is not None and pk["sample_peak_dbfs"] is not None:
        if lv["rms_dbfs"] > pk["sample_peak_dbfs"] + 1e-6:
            errors.append("RMS above sample peak")
    if ld["integrated_lufs"] is not None and not (-80.0 <= ld["integrated_lufs"] <= 10.0):
        errors.append("integrated loudness outside physical range")
    if ld["loudness_range_lu"] is not None and ld["loudness_range_lu"] < 0:
        errors.append("negative loudness range")
    st = report.get("stereo")
    if st and st["correlation"] is not None and not (-1.0001 <= st["correlation"] <= 1.0001):
        errors.append("correlation outside [-1, 1]")
    return {"passed": not errors, "errors": errors}
