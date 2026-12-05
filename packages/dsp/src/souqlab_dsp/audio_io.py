"""Probing, format validation and decoding.

The container/codec is identified by ffprobe from the file's content, never
from its extension. Lossless formats (WAV, AIFF, FLAC) are decoded with
libsndfile, which is bit-exact; MP3 is decoded by FFmpeg, which honours the
LAME/Xing gapless header so encoder delay and padding are trimmed.

Samples are returned as float64 in the range [-1, 1) at the file's own sample
rate and channel count. Nothing is resampled or remixed.
"""

from __future__ import annotations

import json
import shutil
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
import soundfile as sf

SUPPORTED_FORMATS = {
    # ffprobe format_name -> canonical name
    "wav": "wav",
    "aiff": "aiff",
    "flac": "flac",
    "mp3": "mp3",
}
LOSSLESS = {"wav", "aiff", "flac"}

MIN_SAMPLE_RATE = 8_000
MAX_SAMPLE_RATE = 384_000
MAX_CHANNELS = 2  # Phase 1 supports mono and stereo


class UnsupportedAudioError(ValueError):
    """Raised when a file is not a supported, decodable audio file.

    `code` is a stable machine-readable reason shown to the user.
    """

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


@dataclass(frozen=True)
class ProbeResult:
    format: str  # canonical: wav | aiff | flac | mp3
    codec: str
    sample_rate: int
    channels: int
    duration_seconds: float
    bit_depth: int | None  # None for lossy codecs
    bit_rate: int | None
    raw: dict = field(repr=False, compare=False, default_factory=dict)


@dataclass
class AudioBuffer:
    """Decoded audio. `samples` has shape (frames, channels), float64."""

    samples: np.ndarray
    sample_rate: int
    probe: ProbeResult | None = None

    @property
    def channels(self) -> int:
        return int(self.samples.shape[1])

    @property
    def frames(self) -> int:
        return int(self.samples.shape[0])

    @property
    def duration_seconds(self) -> float:
        return self.frames / self.sample_rate


def _require(binary: str) -> str:
    path = shutil.which(binary)
    if path is None:
        raise RuntimeError(f"{binary} is required but was not found on PATH")
    return path


def probe(path: str | Path, *, max_duration_seconds: float | None = None) -> ProbeResult:
    """Identify and validate an audio file with ffprobe.

    Raises UnsupportedAudioError with a user-facing reason when the file is not
    a supported mono/stereo WAV, AIFF, FLAC or MP3.
    """
    ffprobe = _require("ffprobe")
    proc = subprocess.run(
        [
            ffprobe,
            "-v", "error",
            "-print_format", "json",
            "-show_format",
            "-show_streams",
            str(path),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise UnsupportedAudioError(
            "unreadable", "The file could not be read as audio (it may be corrupt or not an audio file)."
        )
    info = json.loads(proc.stdout or "{}")
    fmt = info.get("format", {})
    format_names = set((fmt.get("format_name") or "").split(","))
    canonical = next((SUPPORTED_FORMATS[n] for n in format_names if n in SUPPORTED_FORMATS), None)
    if canonical is None:
        raise UnsupportedAudioError(
            "unsupported_format",
            f"Unsupported format '{fmt.get('format_name')}'. Upload WAV, AIFF, FLAC or MP3.",
        )
    audio_streams = [s for s in info.get("streams", []) if s.get("codec_type") == "audio"]
    if len(audio_streams) != 1:
        raise UnsupportedAudioError(
            "stream_count", f"Expected exactly one audio stream, found {len(audio_streams)}."
        )
    st = audio_streams[0]
    codec = st.get("codec_name") or ""
    if canonical == "mp3" and codec != "mp3":
        raise UnsupportedAudioError("unsupported_codec", f"MP3 container with codec '{codec}'.")
    if canonical in LOSSLESS and canonical != "flac" and not codec.startswith("pcm_"):
        raise UnsupportedAudioError(
            "unsupported_codec", f"{canonical.upper()} files must contain PCM audio, found '{codec}'."
        )
    if canonical == "flac" and codec != "flac":
        raise UnsupportedAudioError("unsupported_codec", f"FLAC container with codec '{codec}'.")

    sample_rate = int(st.get("sample_rate") or 0)
    channels = int(st.get("channels") or 0)
    if not (MIN_SAMPLE_RATE <= sample_rate <= MAX_SAMPLE_RATE):
        raise UnsupportedAudioError("sample_rate", f"Unsupported sample rate {sample_rate} Hz.")
    if channels < 1 or channels > MAX_CHANNELS:
        raise UnsupportedAudioError(
            "channels", f"{channels} channels found. Mono and stereo files are supported."
        )

    duration = st.get("duration") or fmt.get("duration")
    try:
        duration_s = float(duration)
    except (TypeError, ValueError):
        raise UnsupportedAudioError("duration", "Could not determine the file's duration.")
    if not np.isfinite(duration_s) or duration_s <= 0:
        raise UnsupportedAudioError("duration", "The file contains no audio.")
    if max_duration_seconds is not None and duration_s > max_duration_seconds:
        raise UnsupportedAudioError(
            "too_long",
            f"The file is {duration_s / 60:.1f} minutes long; the limit is {max_duration_seconds / 60:.0f} minutes.",
        )

    bit_depth: int | None = None
    if canonical in LOSSLESS:
        raw_bits = st.get("bits_per_raw_sample") or st.get("bits_per_sample")
        try:
            bit_depth = int(raw_bits) or None
        except (TypeError, ValueError):
            bit_depth = None
    bit_rate = st.get("bit_rate") or fmt.get("bit_rate")
    return ProbeResult(
        format=canonical,
        codec=codec,
        sample_rate=sample_rate,
        channels=channels,
        duration_seconds=duration_s,
        bit_depth=bit_depth,
        bit_rate=int(bit_rate) if bit_rate else None,
        raw=info,
    )


def decode(path: str | Path, *, max_duration_seconds: float | None = None) -> AudioBuffer:
    """Probe, validate and decode an audio file to float64."""
    info = probe(path, max_duration_seconds=max_duration_seconds)
    if info.format in LOSSLESS:
        data, sr = sf.read(str(path), dtype="float64", always_2d=True)
        if sr != info.sample_rate or data.shape[1] != info.channels:
            raise UnsupportedAudioError(
                "decode_mismatch", "Decoded audio does not match the file header."
            )
    else:
        ffmpeg = _require("ffmpeg")
        proc = subprocess.run(
            [
                ffmpeg,
                "-v", "error",
                "-nostdin",
                "-i", str(path),
                "-map", "0:a:0",
                "-f", "f64le",
                "-acodec", "pcm_f64le",
                "-ar", str(info.sample_rate),
                "-ac", str(info.channels),
                "-",
            ],
            capture_output=True,
            check=False,
        )
        if proc.returncode != 0:
            raise UnsupportedAudioError("decode_failed", "FFmpeg could not decode the file.")
        data = np.frombuffer(proc.stdout, dtype="<f8").reshape(-1, info.channels).copy()
        sr = info.sample_rate
    if data.shape[0] == 0:
        raise UnsupportedAudioError("empty", "The file contains no audio samples.")
    if not np.all(np.isfinite(data)):
        raise UnsupportedAudioError("non_finite", "The file contains invalid (NaN or infinite) samples.")
    return AudioBuffer(samples=data, sample_rate=int(sr), probe=info)
