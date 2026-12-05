"""Mastering: loudness targeting through the true-peak limiter, measured independently."""
from __future__ import annotations

import numpy as np
import pytest
from scipy import signal

from souqlab_dsp.loudness import measure_loudness
from souqlab_dsp.master import PROFILES, MasterError, master, normalize_settings
from souqlab_dsp.process import ChainError
from souqlab_dsp.truepeak import measure_true_peak, strict_true_peak

from signals import pink_noise

SR = 44100
SECONDS = 16


def song(level_db: float = -20.0, seed: int = 3) -> np.ndarray:
    """Pink-noise 'music' with a beat (transients every 0.5 s), a quiet verse and a loud chorus."""
    n = SECONDS * SR
    t = np.arange(n) / SR
    beat = 1.0 + 3.0 * np.exp(-(t % 0.5) / 0.03)  # ~12 dB transients
    section = np.where(t < SECONDS / 2, 0.5, 1.0)  # verse 6 dB below chorus
    m = pink_noise(SECONDS, SR, level_db, seed) * beat * section
    side = pink_noise(SECONDS, SR, level_db - 12, seed + 1) * section
    x = np.stack([m + side, m - side], axis=1)
    return signal.sosfiltfilt(signal.butter(4, 25, "highpass", fs=SR, output="sos"), x, axis=0)


def measured(y):
    lufs = measure_loudness(y, SR).integrated_lufs
    tp = measure_true_peak(y, SR, np.array([0, y.shape[0]])).true_peak_dbtp
    return lufs, tp


@pytest.mark.parametrize("slug", list(PROFILES))
def test_every_profile_reaches_its_target_under_the_ceiling(slug):
    p = PROFILES[slug]
    s = normalize_settings(p["target_lufs"], p["ceiling_dbtp"], p["chain"], p["limiter_release_ms"])
    y, rep = master(song(), SR, s)
    lufs, tp = measured(y)  # independent of the report
    assert abs(lufs - p["target_lufs"]) <= 0.1
    assert tp <= p["ceiling_dbtp"]
    assert rep["passed"] and rep["checks"]["target_reached"] and rep["checks"]["true_peak_under_ceiling"]
    assert abs(rep["achieved_lufs"] - lufs) < 1e-9 and abs(rep["true_peak_bs1770_dbtp"] - tp) < 1e-9
    # also under the ceiling for a much finer reconstruction than the BS.1770 meter's
    assert strict_true_peak(y, SR) <= p["ceiling_dbtp"] and rep["true_peak_dbtp"] >= tp
    assert len(rep["iterations"]) <= 10


@pytest.mark.parametrize("target,ceiling", [(-14.0, -1.0), (-9.0, -0.3), (-12.0, -2.0), (-20.0, -1.0)])
def test_custom_targets(target, ceiling):
    s = normalize_settings(target, ceiling, [])
    y, rep = master(song(), SR, s)
    lufs, tp = measured(y)
    assert abs(lufs - target) <= 0.1 and tp <= ceiling and strict_true_peak(y, SR) <= ceiling


def test_input_level_does_not_change_the_master():
    s = normalize_settings(-11.0, -1.0, PROFILES["pop"]["chain"])
    quiet, _ = master(song(-34.0), SR, s)
    loud, _ = master(song(-14.0), SR, s)
    assert np.max(np.abs(quiet - loud)) < 1e-6


def test_a_quiet_target_leaves_the_limiter_idle():
    y, rep = master(song(), SR, normalize_settings(-24.0, -1.0, []))
    assert rep["limiter"]["max_gain_reduction_db"] == 0.0
    # with nothing in the chain and no limiting, the master is the mix scaled by one gain
    x = song()
    g = np.sum(y * x) / np.sum(x * x)
    assert np.max(np.abs(y - g * x)) < 1e-9


def test_loud_targets_report_the_limiting_honestly():
    _, quiet = master(song(), SR, normalize_settings(-14.0, -1.0, []))
    _, loud = master(song(), SR, normalize_settings(-7.0, -1.0, []))
    assert loud["limiter"]["max_gain_reduction_db"] > quiet["limiter"]["max_gain_reduction_db"]
    assert any("transients will be flattened" in w for w in loud["warnings"])
    assert any("Streaming services" in w for w in loud["warnings"])
    assert not any("Streaming services" in w for w in quiet["warnings"])


def test_deterministic():
    s = normalize_settings(-10.0, -1.0, PROFILES["rock"]["chain"])
    a, ra = master(song(), SR, s)
    b, rb = master(song(), SR, s)
    assert np.array_equal(a, b) and ra["settings_hash"] == rb["settings_hash"]
    assert normalize_settings(-10.5, -1.0, PROFILES["rock"]["chain"]) != s


def test_invalid_settings_are_rejected():
    with pytest.raises(ChainError, match="limiter"):
        normalize_settings(-14, -1, [{"type": "limiter", "params": {}}])
    with pytest.raises(ChainError, match="Target"):
        normalize_settings(-3, -1, [])
    with pytest.raises(ChainError, match="ceiling"):
        normalize_settings(-14, 0.5, [])
    with pytest.raises(MasterError) as e:
        master(np.zeros((SR * 2, 2)), SR, normalize_settings(-14, -1, []))
    assert e.value.code == "too_quiet"


def test_strict_true_peak_finds_intersample_peaks():
    # a full-scale sine at fs/4 sampled 45 degrees off its peaks: samples at 0.707, real peak 1.0 (+3 dB)
    n = np.arange(SR)
    x = np.sin(2 * np.pi * (SR / 4) * n / SR + np.pi / 4) * 0.5 * np.hanning(SR)  # no abrupt start
    assert abs(strict_true_peak(x, SR) - 20 * np.log10(0.5)) < 0.05
    assert 20 * np.log10(np.abs(x).max()) < strict_true_peak(x, SR) - 2.9
