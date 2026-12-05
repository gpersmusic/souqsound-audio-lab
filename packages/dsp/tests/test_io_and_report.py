"""File-level tests: format validation, decoding, full reports, and an
independent cross-check against FFmpeg's ebur128 filter."""

import json
import re
import subprocess

import numpy as np
import pytest
import soundfile as sf

from signals import fade, pink_noise, sine, stereo, white_noise
from souqlab_dsp import UnsupportedAudioError, analyze, decode, probe


def music_like(sr, seconds=20, seed=0):
    """A deterministic test 'mix': kick-like bursts, bass, pink-noise bed, a
    louder second half, slightly different channels."""
    n = int(seconds * sr)
    t = np.arange(n) / sr
    rng = np.random.default_rng(seed)
    kick = np.zeros(n)
    for beat in np.arange(0, seconds, 0.5):
        i = int(beat * sr)
        m = min(n - i, int(0.25 * sr))
        tt = np.arange(m) / sr
        kick[i : i + m] += 0.6 * np.sin(2 * np.pi * (50 + 80 * np.exp(-tt * 30)) * tt) * np.exp(-tt * 12)
    bass = 0.25 * np.sin(2 * np.pi * 55 * t) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t))
    bed_l = pink_noise(seconds, sr, -26, seed + 1)
    bed_r = pink_noise(seconds, sr, -26, seed + 2)
    env = np.where(t < seconds / 2, 0.5, 1.0)
    left = (kick + bass + bed_l) * env
    right = (kick + bass + bed_r) * env
    del rng
    return fade(left, sr), fade(right, sr)


def write(path, data, sr, subtype=None, fmt=None):
    sf.write(str(path), data, sr, subtype=subtype, format=fmt)
    return path


@pytest.mark.parametrize(
    "ext,fmt,subtype,bits",
    [
        ("wav", "WAV", "PCM_16", 16),
        ("wav", "WAV", "PCM_24", 24),
        ("wav", "WAV", "FLOAT", 32),
        ("aiff", "AIFF", "PCM_24", 24),
        ("flac", "FLAC", "PCM_24", 24),
    ],
)
def test_lossless_roundtrip_is_bit_exact(tmp_path, ext, fmt, subtype, bits):
    sr = 48000
    x = stereo(*[sine(f, 1, sr, -6) for f in (440, 660)])
    p = write(tmp_path / f"a.{ext}", x, sr, subtype, fmt)
    expected, _ = sf.read(str(p), dtype="float64", always_2d=True)
    buf = decode(p)
    assert buf.sample_rate == sr and buf.channels == 2
    assert buf.probe.format == ext
    assert buf.probe.bit_depth == bits
    assert np.array_equal(buf.samples, expected)


def test_extension_is_ignored(tmp_path):
    p = write(tmp_path / "really_flac.wav", stereo(sine(440, 1, 44100, -6)), 44100, "PCM_16", "FLAC")
    assert probe(p).format == "flac"


def test_mono_preserved(tmp_path):
    p = write(tmp_path / "m.wav", sine(440, 1, 44100, -6)[:, None], 44100, "PCM_24")
    buf = decode(p)
    assert buf.channels == 1
    rep = analyze(buf, include_waveform=False)
    assert rep["stereo"] is None and rep["file"]["channels"] == 1


def test_mp3_decodes_with_gapless_trim(tmp_path):
    sr = 44100
    wav = write(tmp_path / "s.wav", stereo(fade(sine(1000, 5, sr, -10), sr)), sr, "PCM_16")
    mp3 = tmp_path / "s.mp3"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(wav), "-b:a", "320k", str(mp3)], check=True)
    buf = decode(mp3)
    assert buf.probe.format == "mp3" and buf.probe.bit_depth is None
    assert buf.frames == pytest.approx(5 * sr, abs=sr * 0.01)
    rep = analyze(buf, include_waveform=False)
    assert rep["peaks"]["true_peak_dbtp"] == pytest.approx(-10.0, abs=0.3)


@pytest.mark.parametrize("kind", ["text", "ogg", "six_channels", "empty"])
def test_rejects_invalid_files(tmp_path, kind):
    if kind == "text":
        p = tmp_path / "notes.wav"
        p.write_text("this is not audio")
        code = "unreadable"
    elif kind == "ogg":
        p = write(tmp_path / "a.ogg", stereo(sine(440, 1, 48000, -6)), 48000, "VORBIS", "OGG")
        code = "unsupported_format"
    elif kind == "six_channels":
        p = write(tmp_path / "a.wav", np.zeros((48000, 6)) + 0.01, 48000, "PCM_16")
        code = "channels"
    else:
        p = write(tmp_path / "a.wav", np.zeros((0, 2)), 48000, "PCM_16")
        code = None
    with pytest.raises(UnsupportedAudioError) as err:
        decode(p)
    if code:
        assert err.value.code == code


def test_duration_limit(tmp_path):
    p = write(tmp_path / "a.wav", stereo(sine(440, 3, 8000, -6)), 8000, "PCM_16")
    with pytest.raises(UnsupportedAudioError) as err:
        decode(p, max_duration_seconds=2)
    assert err.value.code == "too_long"


def test_report_is_deterministic(tmp_path):
    sr = 44100
    p = write(tmp_path / "mix.wav", stereo(*music_like(sr)), sr, "PCM_24")
    a = analyze(decode(p))
    b = analyze(decode(p))
    assert json.dumps(a, sort_keys=True) == json.dumps(b, sort_keys=True)
    assert a["validation"]["passed"]
    json.dumps(a, allow_nan=False)  # strictly valid JSON, no NaN/Infinity


def ffmpeg_ebur128(path):
    out = subprocess.run(
        ["ffmpeg", "-nostats", "-hide_banner", "-i", str(path), "-filter_complex", "ebur128=peak=true", "-f", "null", "-"],
        capture_output=True, text=True, check=True,
    ).stderr
    summary = out[out.rfind("Summary:"):]
    get = lambda pat: float(re.search(pat, summary, re.S).group(1))  # noqa: E731
    return {
        "I": get(r"I:\s+(-?[\d.]+) LUFS"),
        "LRA": get(r"LRA:\s+(-?[\d.]+) LU"),
        "TP": get(r"True peak:.*?Peak:\s+(-?[\d.]+) dBFS"),
    }


@pytest.mark.parametrize("sr", [44100, 48000])
@pytest.mark.parametrize("seed", [0, 1])
def test_cross_check_against_ffmpeg_ebur128(tmp_path, sr, seed):
    p = write(tmp_path / "mix.wav", stereo(*music_like(sr, 30, seed)), sr, "FLOAT")
    rep = analyze(decode(p), include_waveform=False)
    ref = ffmpeg_ebur128(p)
    assert rep["loudness"]["integrated_lufs"] == pytest.approx(ref["I"], abs=0.1)
    assert rep["loudness"]["loudness_range_lu"] == pytest.approx(ref["LRA"], abs=0.6)
    assert rep["peaks"]["true_peak_dbtp"] == pytest.approx(ref["TP"], abs=0.2)


def test_findings_on_a_mix_with_known_problems(tmp_path):
    sr = 48000
    left, right = music_like(sr, 20, 3)
    right = -right  # polarity-inverted channel
    left = left + 0.003  # DC offset (-50 dBFS)
    left[sr * 5 : sr * 5 + 20] = 1.0  # clipped run
    p = write(tmp_path / "bad.wav", np.stack([left, right], 1), sr, "FLOAT")
    rep = analyze(decode(p), include_waveform=False)
    codes = {f["code"] for f in rep["findings"]}
    assert {"clipping", "negative_correlation", "dc_offset", "mono_loss", "low_band_width"} <= codes


def test_waveform_peaks_shape(tmp_path):
    sr = 44100
    p = write(tmp_path / "w.wav", stereo(sine(100, 2, sr, -6)), sr, "PCM_16")
    wf = analyze(decode(p))["_waveform"]
    assert wf["channels"] == 2 and len(wf["data"][0]) == 2 * wf["buckets"]
    assert max(wf["data"][0]) == pytest.approx(10 ** (-6 / 20), abs=0.01)
