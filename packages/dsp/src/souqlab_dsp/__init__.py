"""Souqsound Audio Lab DSP core.

Pure, deterministic measurement functions. Nothing in this package touches the
network or a database; every function takes samples in and returns numbers out,
so each one can be validated against signals whose correct answer is known.
"""

DSP_VERSION = "0.1.0"

from .audio_io import AudioBuffer, ProbeResult, UnsupportedAudioError, decode, probe  # noqa: E402
from .analyze import analyze, AnalysisSettings  # noqa: E402

__all__ = [
    "DSP_VERSION",
    "AudioBuffer",
    "ProbeResult",
    "UnsupportedAudioError",
    "decode",
    "probe",
    "analyze",
    "AnalysisSettings",
]
