"""Mix Doctor on test mixes built to contain (or not contain) known problems."""

from __future__ import annotations

import numpy as np
import pytest
from scipy import signal

from souqlab_dsp import analyze
from souqlab_dsp.audio_io import AudioBuffer
from souqlab_dsp.diagnose import correction_chain, diagnose, masking
from souqlab_dsp.process import normalize_chain, render_chain
from souqlab_dsp.process.filters import apply_sos, peaking_sos, shelf_sos

from signals import db_to_amp, pink_noise, sine

SR = 44100
SECONDS = 20


def base_mix(seed: int = 1) -> np.ndarray:
    """Pink noise (flat in 1/6-octave bands), mostly centred, with mild width."""
    m = pink_noise(SECONDS, SR, -20, seed)
    sl = pink_noise(SECONDS, SR, -32, seed + 100)
    sr_ = pink_noise(SECONDS, SR, -32, seed + 200)
    x = np.stack([m + sl, m + sr_], axis=1)
    # real mixes have no content below ~20 Hz; synthetic pink noise does
    return signal.sosfiltfilt(signal.butter(4, 25, "highpass", fs=SR, output="sos"), x, axis=0)


def run_doctor(x: np.ndarray) -> dict:
    rep = analyze(AudioBuffer(samples=x, sample_rate=SR), include_waveform=False)
    return diagnose(rep, x, SR)


def issues(d: dict) -> dict[str, dict]:
    return {r["issue_type"]: r for r in d["recommendations"]}


@pytest.fixture(scope="module")
def clean():
    return run_doctor(base_mix())


def test_clean_mix_has_no_tonal_or_stereo_issues(clean):
    found = set(issues(clean))
    assert not found & {"boom", "mud", "boxy", "harsh", "dull", "rumble", "sibilance", "wide_low_end", "dc_offset",
                        "clipping", "phase"}, found
    dev = [v for v in clean["spectrum_trend"]["deviation_db"] if v is not None]
    assert max(abs(v) for v in dev) < 1.5


@pytest.mark.parametrize("issue,freq,q", [("mud", 250, 1.2), ("harsh", 3500, 1.5), ("boxy", 700, 1.4), ("boom", 80, 1.0)])
def test_tonal_bump_is_found_at_the_right_frequency(issue, freq, q):
    x = apply_sos(base_mix(2), peaking_sos(freq, 7.0, q, SR))
    found = issues(run_doctor(x))
    assert issue in found, list(found)
    r = found[issue]
    f = r["suggested_correction"]["params"]["freq_hz"]
    assert freq / 2 ** (1 / 3) <= f <= freq * 2 ** (1 / 3)
    assert r["suggested_correction"]["params"]["gain_db"] < 0
    others = {"mud", "harsh", "boxy", "boom"} - {issue}
    assert not others & set(found)


def test_applying_the_suggested_cut_fixes_the_mud():
    x = apply_sos(base_mix(3), peaking_sos(250, 7.0, 1.2, SR))
    before = run_doctor(x)
    chain = normalize_chain(correction_chain([r for r in before["recommendations"] if r["issue_type"] == "mud"]))
    y, _ = render_chain(x, SR, chain)
    after = issues(run_doctor(y))
    b = issues(before)["mud"]["measured_value"]
    a = after["mud"]["measured_value"] if "mud" in after else 0.0
    assert a < b * 0.5


def test_dull_top_end_but_not_for_band_limited_files():
    x = base_mix(4)
    found = issues(run_doctor(apply_sos(x, shelf_sos("high", 8000, -10, SR))))
    assert "dull" in found
    assert "dull" not in issues(run_doctor(apply_sos(x, shelf_sos("high", 8000, -3, SR))))
    lp = signal.butter(12, 16000, "lowpass", fs=SR, output="sos")
    mp3ish = run_doctor(apply_sos(x, lp))
    assert "dull" not in issues(mp3ish)


def test_rumble_and_dc_offset():
    x = base_mix(5)
    x += sine(8, SECONDS, SR, -14)[:, None]
    x += 0.01
    found = issues(run_doctor(x))
    assert "rumble" in found and found["rumble"]["suggested_correction"]["type"] == "highpass"
    assert "dc_offset" in found


def test_wide_low_end_and_its_fix():
    x = base_mix(6)
    t = np.arange(x.shape[0]) / SR
    bass = 0.2 * np.sin(2 * np.pi * 55 * t)
    x[:, 0] += bass
    x[:, 1] -= bass
    d = run_doctor(x)
    found = issues(d)
    assert found["wide_low_end"]["severity"] == "high"
    y, _ = render_chain(x, SR, normalize_chain(correction_chain([found["wide_low_end"]])))
    assert "wide_low_end" not in issues(run_doctor(y))


def _with_sibilance(seed=7, per_minute=30):
    x = base_mix(seed) * 0.5
    rng = np.random.default_rng(seed)
    burst_len = int(0.09 * SR)
    hiss = signal.sosfilt(signal.butter(4, [5500, 8500], "bandpass", fs=SR, output="sos"),
                          rng.standard_normal(x.shape[0]))
    hiss *= db_to_amp(-12) / np.sqrt(np.mean(hiss**2))
    starts = np.arange(int(0.5 * SR), x.shape[0] - burst_len, int(60 / per_minute * SR))
    env = np.zeros(x.shape[0])
    win = np.hanning(burst_len)
    for s in starts:
        env[s:s + burst_len] = win
    x += (hiss * env)[:, None]
    return x, starts


def test_sibilance_detected_and_tamed():
    x, starts = _with_sibilance()
    d = run_doctor(x)
    found = issues(d)
    assert "sibilance" in found, d["measurements"]
    r = found["sibilance"]
    assert d["measurements"]["sibilance"]["events_per_minute"] >= 20
    assert r["measured_value"] >= 10  # dB above the surroundings
    assert 4000 <= r["suggested_correction"]["params"]["freq_hz"] <= 7000
    y, _ = render_chain(x, SR, normalize_chain(correction_chain([r])))
    band = signal.butter(4, [5500, 8500], "bandpass", fs=SR, output="sos")
    bl = int(0.09 * SR)
    ev_in = np.concatenate([signal.sosfiltfilt(band, x[:, 0])[s:s + bl] for s in starts])
    ev_out = np.concatenate([signal.sosfiltfilt(band, y[:, 0])[s:s + bl] for s in starts])
    assert 10 * np.log10(np.mean(ev_in**2) / np.mean(ev_out**2)) > 5
    again = issues(run_doctor(y))
    assert "sibilance" not in again or again["sibilance"]["measured_value"] < r["measured_value"] - 4
    # the rest of the track is barely touched
    mask = np.ones(x.shape[0], bool)
    for s in starts:
        mask[max(0, s - SR // 10):s + bl + SR // 5] = False
    assert np.max(np.abs((y - x)[mask])) < db_to_amp(-40)


def test_no_sibilance_on_clean_mix(clean):
    assert clean["measurements"]["sibilance"]["events_per_minute"] < 8


def test_over_compression_flag():
    x = base_mix(8)
    x = np.tanh(x * 8) * 0.9  # crushed
    found = issues(run_doctor(x))
    assert "over_compression" in found
    assert found["over_compression"]["suggested_correction"] is None


def test_diagnosis_is_deterministic():
    x = apply_sos(base_mix(9), peaking_sos(300, 6, 1, SR))
    assert run_doctor(x) == run_doctor(x)


def test_masking_finds_shared_band():
    a = apply_sos(base_mix(10), peaking_sos(200, 12, 1.5, SR)) * 0.5
    b = apply_sos(base_mix(11), peaking_sos(220, 12, 1.5, SR)) * 0.5
    c = apply_sos(base_mix(12), peaking_sos(4000, 12, 1.5, SR)) * 0.5
    ra, rb, rc = (analyze(AudioBuffer(samples=v, sample_rate=SR), include_waveform=False) for v in (a, b, c))
    ab = masking(ra, rb)
    assert any(r["freq_low_hz"] <= 210 <= r["freq_high_hz"] for r in ab["regions"])
    ac = masking(ra, rc)
    assert not any(r["freq_low_hz"] <= 210 <= r["freq_high_hz"] for r in ac["regions"])
