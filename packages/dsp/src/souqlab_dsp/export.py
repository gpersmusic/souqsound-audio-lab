"""File export: WAV/FLAC at 16/24-bit with TPDF dither, 32-bit float WAV, MP3.

Nothing is clipped silently. PCM formats refuse audio with sample peaks above
full scale; the caller must lower the gain or limit first. Every export is
re-opened and compared with the audio it was made from (see `verify_export`).
"""

from __future__ import annotations

import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import soundfile as sf

from .audio_io import decode, probe
from .loudness import measure_loudness, subblock_bounds
from .truepeak import measure_true_peak

FORMATS = {
    "wav32f": {"ext": "wav", "format": "wav", "label": "WAV 32-bit float", "bits": None, "subtype": "FLOAT"},
    "wav24": {"ext": "wav", "format": "wav", "label": "WAV 24-bit", "bits": 24, "subtype": "PCM_24"},
    "wav16": {"ext": "wav", "format": "wav", "label": "WAV 16-bit (dithered)", "bits": 16, "subtype": "PCM_16"},
    "flac24": {"ext": "flac", "format": "flac", "label": "FLAC 24-bit", "bits": 24, "subtype": "PCM_24"},
    "flac16": {"ext": "flac", "format": "flac", "label": "FLAC 16-bit (dithered)", "bits": 16, "subtype": "PCM_16"},
    "mp3_320": {"ext": "mp3", "format": "mp3", "label": "MP3 320 kbps", "bits": None, "subtype": None},
}


class ExportError(ValueError):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


@dataclass
class Exported:
    path: Path
    fmt: str
    bit_depth: int | None
    warnings: list[str]


def quantize(x: np.ndarray, bits: int, seed: int = 0) -> np.ndarray:
    """TPDF-dithered quantisation to `bits`, returned as float in [-1, 1).
    Deterministic for a given seed."""
    q = 2.0 ** (bits - 1)
    rng = np.random.default_rng(seed)
    d = rng.random(x.shape) - rng.random(x.shape)  # triangular, +-1 LSB
    y = np.round(x * q + d)
    np.clip(y, -q, q - 1, out=y)  # only reachable by dither at the very top
    return y / q


def write_export(x: np.ndarray, sr: int, fmt: str, dest: Path, *, seed: int = 0) -> Exported:
    if fmt not in FORMATS:
        raise ExportError("format", f"Unknown export format {fmt!r}.")
    spec = FORMATS[fmt]
    peak = float(np.max(np.abs(x))) if x.size else 0.0
    warnings: list[str] = []
    if spec["bits"] or spec["format"] == "mp3":
        if peak > 1.0:
            raise ExportError(
                "over_full_scale",
                f"The audio peaks at {20 * np.log10(peak):+.2f} dBFS. {spec['label']} cannot hold peaks above "
                "0 dBFS, so the export would clip. Lower the gain or add the true-peak limiter, render again, "
                "then export.")
    if spec["bits"]:
        data = quantize(x, spec["bits"], seed)
        sf.write(str(dest), data, sr, format=spec["format"].upper(), subtype=spec["subtype"])
        return Exported(dest, fmt, spec["bits"], warnings)
    if fmt == "wav32f":
        sf.write(str(dest), x.astype(np.float32), sr, format="WAV", subtype="FLOAT")
        return Exported(dest, fmt, 32, warnings)
    # MP3 via LAME, from a float WAV so nothing is truncated on the way in
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "in.wav"
        sf.write(str(src), x.astype(np.float32), sr, format="WAV", subtype="FLOAT")
        r = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", str(src),
                            "-c:a", "libmp3lame", "-b:a", "320k", "-write_xing", "1", str(dest)],
                           capture_output=True, text=True)
    if r.returncode != 0:
        raise ExportError("encoder", "The MP3 encoder failed: " + r.stderr.strip()[:300])
    if sr not in (32000, 44100, 48000):
        warnings.append(f"MP3 does not support {sr} Hz; check the export's sample rate.")
    return Exported(dest, fmt, None, warnings)


def _measure(x: np.ndarray, sr: int) -> dict:
    ld = measure_loudness(x, sr)
    tp = measure_true_peak(x, sr, subblock_bounds(x.shape[0], sr))
    return {"integrated_lufs": None if ld.integrated_lufs is None else round(ld.integrated_lufs, 2),
            "true_peak_dbtp": None if tp.true_peak_dbtp is None else round(tp.true_peak_dbtp, 2)}


def verify_export(source: np.ndarray, sr: int, exp: Exported) -> dict:
    """Re-opens the exported file and checks it against the source audio."""
    info = probe(exp.path)
    back = decode(exp.path)
    spec = FORMATS[exp.fmt]
    checks: dict = {
        "format": info.format == spec["format"],
        "channels": back.channels == source.shape[1],
    }
    before, after = _measure(source, sr), _measure(back.samples, back.sample_rate)
    if spec["format"] == "mp3":
        checks["sample_rate"] = back.sample_rate == sr
        checks["duration"] = abs(back.frames / back.sample_rate - source.shape[0] / sr) <= 0.01
        lufs_tol = 0.3
    else:
        checks["sample_rate"] = back.sample_rate == sr
        checks["duration"] = back.frames == source.shape[0]
        if back.frames == source.shape[0]:
            err = float(np.max(np.abs(back.samples - source))) if source.size else 0.0
            lsb = 2.0 ** (1 - exp.bit_depth) if spec["bits"] else 2.0 ** -23 * max(1.0, float(np.max(np.abs(source))))
            # dither adds at most +-1 LSB plus rounding: 1.5 LSB; float32 is within its own rounding
            checks["samples_match"] = err <= (1.5 * lsb if spec["bits"] else lsb)
            checks["max_sample_error"] = err
        else:
            checks["samples_match"] = False
        lufs_tol = 0.05
    if before["integrated_lufs"] is not None and after["integrated_lufs"] is not None:
        checks["loudness_preserved"] = abs(after["integrated_lufs"] - before["integrated_lufs"]) <= lufs_tol
    warnings = list(exp.warnings)
    if after["true_peak_dbtp"] is not None and after["true_peak_dbtp"] > 0:
        warnings.append(f"The exported file has inter-sample peaks up to {after['true_peak_dbtp']:+.2f} dBTP and can "
                        "distort on playback. A true-peak limiter at -1 dBTP avoids this.")
    ok = all(v for k, v in checks.items() if isinstance(v, bool))
    return {"passed": ok, "checks": checks, "source": before, "export": after, "warnings": warnings,
            "bit_depth": exp.bit_depth, "sample_rate": back.sample_rate, "frames": back.frames}
