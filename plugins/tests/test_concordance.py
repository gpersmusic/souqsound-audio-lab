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


def _master(tmp_path, x, sr, profile, trim, loud, intensity=None):
    i, o = write(tmp_path, x), tmp_path / "out.f64"
    extra = [] if intensity is None else [str(intensity)]
    return json.loads(run(tmp_path, ["master", str(i), str(o), str(sr), str(profile), str(trim), "1", "1",
                                     str(loud), "-1", *extra])), read(o, 2)


def test_intensity_half_is_the_profile(tmp_path):
    """At 50 % the intensity macro leaves the Lab's chain untouched."""
    x = music_like(48000, 6.0, seed=5)
    _, a = _master(tmp_path, x, 48000, 1, 0.0, 4.0)
    _, b = _master(tmp_path, x, 48000, 1, 0.0, 4.0, 0.5)
    np.testing.assert_array_equal(a, b)


def test_intensity_is_audible(tmp_path):
    """More intensity: more air (energy above 8 kHz) and more glue (smaller crest factor
    before the limiter is reached), so the difference is heard, not only measured."""
    from scipy import signal as sg
    sr = 48000
    x = music_like(sr, 8.0, seed=6) * 0.5
    def air(y):
        hi = sg.sosfilt(sg.butter(4, 8000, btype="highpass", fs=sr, output="sos"), y, axis=0)
        return 10 * np.log10(np.mean(hi ** 2) / np.mean(y ** 2))
    def swing(y):  # spread of the 100 ms levels, in dB: what a compressor narrows
        w = int(0.1 * sr)
        e = np.sqrt(np.mean(y[: len(y) // w * w].reshape(-1, w, 2) ** 2, axis=(1, 2)))
        return np.std(20 * np.log10(e[e > 1e-6]))
    trim = -18.0 - measure_loudness(x, sr).integrated_lufs  # the working level, as Auto sets it
    out = {k: _master(tmp_path, x, sr, 0, trim, -6.0, k)[1] for k in (0.0, 0.5, 1.0)}
    assert air(out[1.0]) > air(out[0.5]) + 1.0
    assert swing(out[1.0]) < swing(out[0.0]) - 0.3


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


# ------------------------------------------------------------- Mix Doctor
def problem_mix(sr: int, kind: str, seconds: float = 14.0, seed: int = 3) -> np.ndarray:
    """Pink-ish stereo noise shaped like a mix, with one problem added."""
    from scipy import signal as sg

    rng = np.random.default_rng(seed)
    n = int(sr * seconds)
    white = rng.standard_normal((n, 2))
    b, a = [0.049922035, -0.095993537, 0.050612699, -0.004408786], [1, -2.494956002, 2.017265875, -0.522189400]
    pink = sg.lfilter(b, a, white, axis=0)
    common = sg.lfilter(b, a, rng.standard_normal(n))
    x = 0.6 * common[:, None] + 0.4 * pink
    x = sg.sosfilt(sg.butter(2, 30, btype="highpass", fs=sr, output="sos"), x, axis=0)
    t = np.arange(n) / sr
    x *= (0.8 + 0.2 * np.sin(2 * np.pi * 0.25 * t))[:, None]
    def band(lo, hi, gain):
        sos = sg.butter(2, [lo, hi], btype="bandpass", fs=sr, output="sos")
        return sg.sosfilt(sos, x, axis=0) * gain
    if kind == "boomy":
        x = x + band(60, 100, 2.5)
    elif kind == "muddy":
        x = x + band(200, 400, 1.6)
    elif kind == "harsh":
        x = x + band(2500, 4000, 1.6)
    elif kind == "dull":
        x = apply_sos(x, shelf_sos("high", 7000.0, -10.0, sr))
    elif kind == "wide_bass":
        bass = 0.3 * np.sin(2 * np.pi * 55 * t)
        x = x + np.stack([bass, -bass], axis=1)
    elif kind == "rumble":
        x = x + 0.4 * np.sin(2 * np.pi * 9 * t)[:, None]
    elif kind == "dc":
        x = x + 0.01
    x = x / np.max(np.abs(x)) * 0.5
    if kind == "clipping":
        x = np.clip(x * 3.0, -1.0, 1.0)
    return np.ascontiguousarray(x)


@pytest.mark.parametrize("kind", ["clean", "boomy", "muddy", "harsh", "dull", "wide_bass", "rumble", "dc", "clipping"])
@pytest.mark.parametrize("sr", [44100, 48000])
def test_mix_doctor_matches_lab(tmp_path, kind, sr):
    from souqlab_dsp.analyze import analyze
    from souqlab_dsp.audio_io import AudioBuffer
    from souqlab_dsp.diagnose import diagnose

    x = problem_mix(sr, kind)
    out = json.loads(run(tmp_path, ["doctor", str(write(tmp_path, x)), str(sr), "2"]))
    report = analyze(AudioBuffer(x, sr), include_waveform=False)
    diag = diagnose(report, x, sr)

    ref_levels = report["spectrum"]["band_levels_dbfs"]
    assert len(out["levels"]) == len(ref_levels)
    for a, b in zip(out["levels"], ref_levels):
        assert (a is None) == (b is None)
        if a is not None:
            assert abs(a - b) < 0.011
    st = report["stereo"]
    assert out["low_corr"] == pytest.approx(st["low_band_correlation"], abs=1e-3)
    assert out["clips"] == report["defects"]["clipping"]["event_count"]
    assert out["plr"] == pytest.approx(report["dynamics"]["plr_db"], abs=0.02)

    # the plugin has every rule except resonances and sibilance (they need the whole file)
    ref = [(r["issue_type"], r["severity"], r["suggested_correction"]) for r in diag["recommendations"]
           if r["issue_type"] not in ("resonance", "sibilance")]
    got = [(i["type"], i["severity"], i) for i in out["issues"]]
    assert [r[0] for r in ref] == [g[0] for g in got], (ref, got)
    assert [r[1] for r in ref] == [g[1] for g in got]
    for (_, _, c), (_, _, i) in zip(ref, got):
        if c and c["type"] in ("peaking_eq", "high_shelf"):
            assert i["freq"] == c["params"]["freq_hz"]
            assert i["gain"] == pytest.approx(c["params"]["gain_db"], abs=0.11)


def test_correction_chain_matches_lab(tmp_path):
    from souqlab_dsp.process.chain import render_chain

    sr = 48000
    x = problem_mix(sr, "boomy", seconds=4.0)
    mods = [
        {"type": "bass_mono", "params": {"freq_hz": 120.0, "amount": 1.0}},
        {"type": "peaking_eq", "params": {"freq_hz": 80.0, "gain_db": -4.2, "q": 1.0}},
        {"type": "high_shelf", "params": {"freq_hz": 10000.0, "gain_db": 2.0}},
        {"type": "highpass", "params": {"freq_hz": 20.0, "order": 4}},
        {"type": "dc_remove", "params": {}},
    ]
    args = [f"{m['type']}:{m['params'].get('freq_hz', 5.0)}:{m['params'].get('gain_db', 0.0)}:"
            f"{m['params'].get('q', 0.707)}:{m['params'].get('order', 1)}" for m in mods]
    p_out = tmp_path / "out.f64"
    run(tmp_path, ["chain", str(write(tmp_path, x)), str(p_out), str(sr), "2", *args])
    got = read(p_out, 2)
    # the Lab's chain without mono bass is causal and must match exactly
    order = ["dc_remove", "highpass", "peaking_eq", "high_shelf"]
    lab = sorted([dict(m, bypass=False) for m in mods if m["type"] != "bass_mono"], key=lambda m: order.index(m["type"]))
    ref, _ = render_chain(x, sr, lab)
    run(tmp_path, ["chain", str(write(tmp_path, x, "in2.f64")), str(tmp_path / "o2.f64"), str(sr), "2", *args[1:]])
    assert np.max(np.abs(read(tmp_path / "o2.f64", 2) - ref)) < 1e-9
    # with mono bass, the side below 120 Hz is gone (the plugin uses a phase-matched crossover)
    from scipy import signal as sg
    side = (got[:, 0] - got[:, 1]) / 2
    low = sg.sosfilt(sg.butter(4, 60, fs=sr, output="sos"), side)
    assert np.sqrt(np.mean(low[sr:] ** 2)) < 1e-3


# ------------------------------------------------------------------- Room
@pytest.mark.parametrize("amount", [1.0, 0.5])
def test_room_applies_lab_export(tmp_path, amount):
    from souqlab_dsp import room as room_dsp

    sr = 48000
    filters = {
        "L": [{"type": "peaking", "freq_hz": 48.5, "gain_db": -6.2, "q": 4.1}, {"type": "peaking", "freq_hz": 112.0, "gain_db": -3.4, "q": 2.5}],
        "R": [{"type": "peaking", "freq_hz": 63.0, "gain_db": -8.0, "q": 6.0}],
    }
    apo = tmp_path / "room.txt"
    apo.write_text(room_dsp.equalizer_apo(filters), encoding="utf-8")
    x = music_like(sr, 3.0)
    out = tmp_path / "out.f64"
    res = subprocess.run([CLI, "room", str(apo), str(write(tmp_path, x)), str(out), str(sr), "2", str(amount)],
                         capture_output=True, text=True, check=True)
    assert res.stderr.split() == ["2", "1"]
    got = read(out, 2)
    for c, ch in enumerate("LR"):
        ref = x[:, c]
        for f in filters[ch]:
            ref = apply_sos(ref, peaking_sos(f["freq_hz"], f["gain_db"] * amount, f["q"], sr))
        assert np.max(np.abs(got[:, c] - ref)) < 1e-9


def test_room_ignores_garbage(tmp_path):
    apo = tmp_path / "room.txt"
    apo.write_text("hello\nFilter 1: ON LP Fc 100 Hz\n", encoding="utf-8")
    res = subprocess.run([CLI, "room", str(apo), str(write(tmp_path, np.zeros((10, 2)))), str(tmp_path / "o"), "48000", "2", "1"])
    assert res.returncode == 4


# ----------------------------------------------------------- Vocal Styles
def voice_like(f: float, sr: int = 48000, seconds: float = 3.0) -> np.ndarray:
    t = np.arange(int(sr * seconds)) / sr
    return 0.3 * np.sin(2 * np.pi * f * t) + 0.15 * np.sin(4 * np.pi * f * t + 0.3) + 0.08 * np.sin(6 * np.pi * f * t + 1)


def vocal(tmp: Path, x: np.ndarray, *, style=0, key=9, scale=0, tune=0.0, doubles=0.0, delay=0.0, space=0.0,
          warmth=0.0, deess=0.0, mix=1.0, sr=48000):
    out = tmp / "v.f64"
    res = subprocess.run([CLI, "vocal", str(write(tmp, x)), str(out), str(sr), "1", str(style), str(key), str(scale),
                          str(tune), str(doubles), str(delay), str(space), str(warmth), str(deess), str(mix)],
                         capture_output=True, text=True, check=True)
    return read(out, 2), int(res.stderr.strip())


def pitch_of(tmp: Path, x: np.ndarray, sr=48000) -> float:
    return json.loads(run(tmp, ["pitch", str(write(tmp, x, "p.f64")), str(sr)]))["hz"]


@pytest.mark.parametrize("f", [82.4, 110.0, 196.0, 261.6, 440.0, 880.0])
def test_pitch_detector_within_3_cents(tmp_path, f):
    hz = pitch_of(tmp_path, voice_like(f, seconds=1.5))
    assert abs(1200 * np.log2(hz / f)) < 3


@pytest.mark.parametrize("f_in,key,scale,f_out", [
    (452.0, 9, 0, 440.0),                         # chromatic: a sharp A comes down to A
    (430.0, 9, 0, 440.0),                         # a flat A goes up to A
    (440 * 2 ** (2.4 / 12), 9, 4, 466.16),        # A hijaz has B flat, not B
    (440 * 2 ** (1.4 / 12), 0, 1, 493.88),        # C major has no A sharp: goes to B
])
def test_pitch_correction_reaches_the_note(tmp_path, f_in, key, scale, f_out):
    y, _ = vocal(tmp_path, voice_like(f_in), key=key, scale=scale, tune=1.0)
    hz = pitch_of(tmp_path, y[-48000:, 0])
    assert abs(1200 * np.log2(hz / f_out)) < 8


def test_vocal_latency_and_dry_alignment(tmp_path):
    x = np.zeros(48000)
    x[1000] = 1.0
    y, lat = vocal(tmp_path, x, mix=0.0)
    assert lat > 0
    assert int(np.argmax(np.abs(y[:, 0]))) == 1000 + lat
    # with tune on but nothing to correct, the wet path keeps the same timing
    y, _ = vocal(tmp_path, x, tune=1.0)
    assert abs(int(np.argmax(np.abs(y[:, 0]))) - (1000 + lat)) < 8


@pytest.mark.parametrize("style", range(7))
def test_every_style_is_stable(tmp_path, style):
    rng = np.random.default_rng(style)
    x = np.concatenate([voice_like(220.0, seconds=2.0), rng.standard_normal(48000) * 0.3, np.zeros(24000)])
    y, _ = vocal(tmp_path, x, style=style, tune=0.8, doubles=0.5, delay=0.5, space=0.6, warmth=0.5, deess=0.5)
    assert np.isfinite(y).all()
    assert np.max(np.abs(y)) < 4.0
    assert np.sqrt(np.mean(y[:48000] ** 2)) > 0.05


# ------------------------------------------------------------------ Vocal Styles: Learn
def melody(midis, note_seconds, sr=48000, vibrato_cents=15.0, detune_cents=0.0, seed=0, gap=0.04):
    """A sung-like line: harmonic notes with vibrato and short gaps between them."""
    rng = np.random.default_rng(seed)
    out = []
    for m in midis:
        n = int(sr * note_seconds)
        t = np.arange(n) / sr
        cents = detune_cents * rng.uniform(-1, 1) + vibrato_cents * np.sin(2 * np.pi * 5.5 * t)
        f = 440 * 2 ** ((m - 69 + cents / 100) / 12)
        ph = 2 * np.pi * np.cumsum(f) / sr
        env = np.minimum(1, np.minimum(t / 0.02, (t[-1] - t) / 0.03 + 1e-9))
        out += [env * (0.3 * np.sin(ph) + 0.15 * np.sin(2 * ph + 0.3) + 0.08 * np.sin(3 * ph + 1)), np.zeros(int(sr * gap))]
    return np.concatenate(out)


def learn(tmp: Path, x: np.ndarray, sr=48000) -> dict:
    return json.loads(run(tmp, ["voicelearn", str(write(tmp, x, "l.f64")), str(sr)]))


A_MINOR = [57, 60, 64, 62, 60, 59, 57, 64, 65, 64, 62, 60, 57, 55, 57, 64, 69, 67, 65, 64]
D_MAJOR = [62, 66, 69, 74, 73, 71, 69, 66, 67, 69, 71, 69, 66, 64, 62, 66, 69, 66, 64, 62]
D_HIJAZ = [62, 63, 66, 67, 69, 67, 66, 63, 62, 63, 66, 69, 70, 69, 67, 66, 63, 62, 66, 63]  # D Eb F# G A Bb C


@pytest.mark.parametrize("notes,key,scale", [(A_MINOR, 9, 2), (D_MAJOR, 2, 1), (D_HIJAZ, 2, 4)])
def test_learn_finds_key_and_scale(tmp_path, notes, key, scale):
    r = learn(tmp_path, melody(notes * 2, 0.45))
    assert r["valid"] and r["key"] == key and r["scale"] == scale, r
    assert min(notes) - 1 <= r["low"] <= min(notes) + 3 and max(notes) - 3 <= r["high"] <= max(notes) + 1


def test_learn_sung_versus_rapped(tmp_path):
    sung = learn(tmp_path, melody(D_MAJOR * 2, 0.8))
    rapped = learn(tmp_path, melody([57, 57, 60, 57, 55, 57, 60, 57] * 12, 0.12, vibrato_cents=5, detune_cents=35))
    assert sung["sustain"] > 0.5 and rapped["sustain"] < 0.2
    assert rapped["drift"] > sung["drift"]
    assert sung["best"][0] == 4                  # Gospel Bright for a long, major, in-tune line
    assert 6 not in rapped["best"][:1]
    assert learn(tmp_path, melody(D_HIJAZ * 2, 0.45))["best"][0] == 6  # Raï Street for hijaz


def test_learn_needs_a_voice(tmp_path):
    assert learn(tmp_path, np.zeros(48000 * 3))["valid"] is False
