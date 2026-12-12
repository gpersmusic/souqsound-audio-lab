"""The C++ real-time DSP must give the same numbers as the Lab's Python DSP.

Run after building the test tool:
    cmake -S plugins -B plugins/build && cmake --build plugins/build
    SOUQ_DSP_CLI=plugins/build/souq_dsp_cli python -m pytest plugins/tests
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

from souqlab_dsp.loudness import measure_loudness
from souqlab_dsp.process import dynamics
from souqlab_dsp.process.filters import apply_sos, butter_sos, peaking_sos, shelf_sos
from souqlab_dsp.truepeak import measure_true_peak

CLI = os.environ.get("SOUQ_DSP_CLI") or shutil.which("souq_dsp_cli")
pytestmark = pytest.mark.skipif(not CLI, reason="souq_dsp_cli not built (set SOUQ_DSP_CLI)")


def music_like(sr: int, seconds: float, seed: int = 1) -> np.ndarray:
    """Stereo test signal with level changes, transients and inter-sample peaks,
    followed by half a second of silence so filter tails end inside the file."""
    rng = np.random.default_rng(seed)
    n = int(sr * seconds)
    t = np.arange(n) / sr
    env = 0.25 + 0.2 * np.sin(2 * np.pi * 0.3 * t) + 0.15 * (np.sin(2 * np.pi * 2.0 * t) > 0.6)
    tone = 0.5 * np.sin(2 * np.pi * 110 * t) + 0.3 * np.sin(2 * np.pi * 997 * t) + 0.2 * np.sin(2 * np.pi * sr / 4 * t + 0.7)
    noise = rng.standard_normal((n, 2)) * 0.15
    x = (tone[:, None] * np.array([1.0, 0.8]) + noise) * env[:, None]
    x[sr // 2: sr // 2 + 40] += 0.6  # a transient
    return np.concatenate([x, np.zeros((sr // 2, 2))]).astype(np.float64)


def run(tmp: Path, args: list[str]) -> str:
    return subprocess.run([CLI, *args], check=True, capture_output=True, text=True).stdout


def write(tmp: Path, x: np.ndarray, name="in.f64") -> Path:
    p = tmp / name
    np.ascontiguousarray(x, dtype="<f8").tofile(p)
    return p


def read(p: Path, ch: int) -> np.ndarray:
    return np.fromfile(p, dtype="<f8").reshape(-1, ch)


@pytest.mark.parametrize("sr", [44100, 48000, 96000])
def test_loudness_and_true_peak_match(tmp_path, sr):
    x = music_like(sr, 12.0)
    out = json.loads(run(tmp_path, ["measure", str(write(tmp_path, x)), str(sr), "2"]))
    ref = measure_loudness(x, sr)
    tp = measure_true_peak(x, sr, np.array([0, x.shape[0]]))
    assert out["integrated_lufs"] == pytest.approx(ref.integrated_lufs, abs=0.01)
    assert out["max_momentary_lufs"] == pytest.approx(ref.max_momentary_lufs, abs=0.001)
    assert out["max_short_term_lufs"] == pytest.approx(ref.max_short_term_lufs, abs=0.001)
    assert out["loudness_range_lu"] == pytest.approx(ref.loudness_range_lu, abs=0.05)
    assert out["true_peak_dbtp"] == pytest.approx(tp.true_peak_dbtp, abs=0.02)


def test_mono_loudness_matches(tmp_path):
    x = music_like(48000, 8.0)[:, :1].copy()
    out = json.loads(run(tmp_path, ["measure", str(write(tmp_path, x)), "48000", "1"]))
    assert out["integrated_lufs"] == pytest.approx(measure_loudness(x, 48000).integrated_lufs, abs=0.01)


def test_silence_has_no_loudness(tmp_path):
    out = json.loads(run(tmp_path, ["measure", str(write(tmp_path, np.zeros((48000 * 4, 2)))), "48000", "2"]))
    assert out["integrated_lufs"] is None and out["true_peak_dbtp"] is None


@pytest.mark.parametrize("args,sos", [
    (["peaking", "{i}", "{o}", "48000", "2", "250", "-4.5", "1.4"], lambda: peaking_sos(250, -4.5, 1.4, 48000)),
    (["peaking", "{i}", "{o}", "48000", "2", "8000", "6", "0.7"], lambda: peaking_sos(8000, 6, 0.7, 48000)),
    (["shelf", "low", "{i}", "{o}", "48000", "2", "80", "3"], lambda: shelf_sos("low", 80, 3, 48000)),
    (["shelf", "high", "{i}", "{o}", "48000", "2", "10000", "-2"], lambda: shelf_sos("high", 10000, -2, 48000)),
    (["pass", "high", "{i}", "{o}", "48000", "2", "25", "2"], lambda: butter_sos("highpass", 25, 2, 48000)),
    (["pass", "high", "{i}", "{o}", "48000", "2", "30", "5"], lambda: butter_sos("highpass", 30, 5, 48000)),
    (["pass", "low", "{i}", "{o}", "44100", "2", "120", "4"], lambda: butter_sos("lowpass", 120, 4, 44100)),
    (["pass", "low", "{i}", "{o}", "48000", "2", "18000", "8"], lambda: butter_sos("lowpass", 18000, 8, 48000)),
])
def test_filters_match(tmp_path, args, sos):
    sr = int(args[args.index("2") - 1])
    x = music_like(sr, 3.0)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, [a.format(i=i, o=o) for a in args])
    np.testing.assert_allclose(read(o, 2), apply_sos(x, sos()), atol=1e-9)


@pytest.mark.parametrize("p", [
    dict(threshold_db=-16, ratio=2, attack_ms=30, release_ms=150, knee_db=6, makeup_db=0, mix=1),
    dict(threshold_db=-24, ratio=8, attack_ms=0.5, release_ms=60, knee_db=0, makeup_db=4, mix=0.6),
])
def test_compressor_matches(tmp_path, p):
    x = music_like(48000, 4.0)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, ["compressor", str(i), str(o), "48000", "2", *(str(p[k]) for k in
        ("threshold_db", "ratio", "attack_ms", "release_ms", "knee_db", "makeup_db", "mix"))])
    ref, _ = dynamics.compressor(x, 48000, **p)
    np.testing.assert_allclose(read(o, 2), ref, atol=1e-9)


@pytest.mark.parametrize("sr,gain_db,ceiling,release", [(48000, 12.0, -1.0, 80.0), (44100, 18.0, -0.3, 50.0),
                                                         (96000, 10.0, -1.0, 120.0)])
def test_limiter_matches_one_offline_pass(tmp_path, sr, gain_db, ceiling, release):
    """The streaming limiter computes the same gain as one pass of the offline one."""
    x = music_like(sr, 4.0) * 10 ** (gain_db / 20)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, ["limiter", str(i), str(o), str(sr), "2", str(ceiling), str(release), "1.5"])
    ref, _ = dynamics.limiter(x, sr, ceiling_dbtp=ceiling, release_ms=release, lookahead_ms=1.5, max_passes=1)
    np.testing.assert_allclose(read(o, 2), ref, atol=1e-7)


def test_limiter_output_stays_under_the_ceiling(tmp_path):
    sr = 48000
    x = music_like(sr, 6.0) * 10 ** (15 / 20)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, ["limiter", str(i), str(o), str(sr), "2", "-1.0", "80", "1.5"])
    y = read(o, 2)
    tp = measure_true_peak(y, sr, np.array([0, y.shape[0]])).true_peak_dbtp
    # BS.1770 true peak (4x) stays at the ceiling; the stricter 8x estimate can read ~0.2 dB higher,
    # which the offline limiter removes with extra passes and a stream cannot
    assert tp <= -1.0 + 0.02


def _rms(v):
    return float(np.sqrt(np.mean(v ** 2)))


def test_bass_mono_centres_the_low_end_and_keeps_the_rest(tmp_path):
    sr = 48000
    t = np.arange(sr * 3) / sr
    mid = 0.3 * np.sin(2 * np.pi * 50 * t) + 0.3 * np.sin(2 * np.pi * 1000 * t)
    side = 0.3 * np.sin(2 * np.pi * 40 * t) + 0.3 * np.sin(2 * np.pi * 3000 * t)
    x = np.stack([mid + side, mid - side], axis=1)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, ["stereo", str(i), str(o), str(sr), "120", "1", "1"])
    y = read(o, 2)[sr:]  # after the filters settle
    s_out = 0.5 * (y[:, 0] - y[:, 1])
    m_out = 0.5 * (y[:, 0] + y[:, 1])
    spec = lambda v, f: 2 * abs(np.fft.rfft(v)[int(round(f * len(v) / sr))]) / len(v)
    assert spec(s_out, 40) < 0.3 * 10 ** (-30 / 20)          # side at 40 Hz removed (> 30 dB down)
    assert spec(s_out, 3000) == pytest.approx(0.3, rel=0.01)  # side above the crossover kept
    assert spec(m_out, 50) == pytest.approx(0.3, rel=0.01)    # mid untouched in level
    assert spec(m_out, 1000) == pytest.approx(0.3, rel=0.01)
    # same as the Lab's offline bass mono in level, within 0.1 dB
    from souqlab_dsp.process.stereo_fx import bass_mono
    ref, _ = bass_mono(x, sr, freq_hz=120, amount=1.0)
    assert 20 * np.log10(_rms(y) / _rms(ref[sr:])) == pytest.approx(0, abs=0.1)


def test_width(tmp_path):
    x = music_like(48000, 2.0)
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    run(tmp_path, ["stereo", str(i), str(o), "48000", "120", "0", "1.5"])
    from souqlab_dsp.process.stereo_fx import stereo_width
    np.testing.assert_allclose(read(o, 2), stereo_width(x, 48000, width=1.5)[0], atol=1e-12)


def _master(tmp_path, x, sr, profile, trim, loud):
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    return json.loads(run(tmp_path, ["master", str(i), str(o), str(sr), str(profile), str(trim), "1", "1",
                                     str(loud), "-1"])), read(o, 2)


@pytest.mark.parametrize("gain", [0.3, 1.0, 2.5])
@pytest.mark.parametrize("profile,target", [(0, -14.0), (3, -9.0), (10, -16.0)])
def test_learn_reaches_the_target_in_three_passes(tmp_path, gain, profile, target):
    """Playing the song three times with "Learn" brings the output within 0.5 LU of the
    profile's target, from a quiet, normal or hot mix, and the true peak stays at the ceiling."""
    sr = 48000
    x = music_like(sr, 20.0, seed=3) * gain
    trim, loud, hist = 0.0, 4.0, []
    for _ in range(3):
        m, y = _master(tmp_path, x, sr, profile, trim, loud)
        r = json.loads(run(tmp_path, ["learn", str(trim), str(loud), str(m["input_lufs"]), str(m["pre_limiter_lufs"]),
                                      str(m["output_lufs"]), str(target), *hist]))
        hist = [str(trim), str(loud), str(m["output_lufs"])] if r["history_valid"] else []
        trim, loud = r["trim"], r["loudness"]
    m, y = _master(tmp_path, x, sr, profile, trim, loud)
    assert m["output_lufs"] == pytest.approx(target, abs=0.5)
    assert measure_loudness(y, sr).integrated_lufs == pytest.approx(m["output_lufs"], abs=0.02)
    assert m["true_peak_dbtp"] <= -1.0 + 0.02
