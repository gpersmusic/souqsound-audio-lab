"""Processing modules: null tests and known-response tests."""

from __future__ import annotations

import numpy as np
import pytest
from scipy import signal

from souqlab_dsp.loudness import subblock_bounds
from souqlab_dsp.process import ChainError, chain_hash, normalize_chain, render_chain
from souqlab_dsp.process.filters import peaking_sos, response_db, shelf_sos
from souqlab_dsp.stereo import measure_stereo
from souqlab_dsp.truepeak import measure_true_peak

from signals import db_to_amp, pink_noise, sine, stereo, white_noise

SR = 48000


def amp_db(x: np.ndarray) -> float:
    """Steady-state level of a sine: RMS * sqrt(2), in dBFS (peak)."""
    return 20 * np.log10(np.sqrt(np.mean(x**2)) * np.sqrt(2))


def run(x, *modules):
    y, _ = render_chain(x, SR, normalize_chain(list(modules)))
    return y


def mod(t, **params):
    return {"type": t, "params": params}


@pytest.fixture(scope="module")
def music_like():
    rng = np.random.default_rng(7)
    left = pink_noise(4, SR, -18, 1) + 0.1 * rng.standard_normal(4 * SR) * 0.1
    right = pink_noise(4, SR, -18, 2)
    return stereo(left, right)


# ------------------------------------------------------------- null tests
NEUTRAL = [
    mod("gain", gain_db=0),
    mod("peaking_eq", freq_hz=1000, gain_db=0, q=1),
    mod("low_shelf", freq_hz=100, gain_db=0),
    mod("high_shelf", freq_hz=8000, gain_db=0),
    mod("compressor", threshold_db=0, ratio=1, attack_ms=10, release_ms=100, knee_db=0, makeup_db=0),
    mod("deesser", freq_hz=6000, threshold_db=0, ratio=4, max_reduction_db=10),
    mod("bass_mono", freq_hz=120, amount=0),
    mod("stereo_width", width=1),
    mod("limiter", ceiling_dbtp=0),
]


@pytest.mark.parametrize("m", NEUTRAL, ids=[m["type"] for m in NEUTRAL])
def test_null(music_like, m):
    y = run(music_like, m)
    residual = np.max(np.abs(y - music_like))
    assert residual < 1e-12, residual


def test_bypass_is_exact(music_like):
    y = run(music_like, {**mod("peaking_eq", freq_hz=300, gain_db=-6, q=1), "bypass": True})
    assert np.array_equal(y, music_like)


# --------------------------------------------------------- EQ responses
@pytest.mark.parametrize("freq,gain,q", [(100, -6, 1.0), (1000, 4.5, 2.0), (6000, -3, 0.7), (250, 12, 4.0)])
def test_peaking_gain_at_centre_matches_design(freq, gain, q):
    sos = peaking_sos(freq, gain, q, SR)
    assert response_db(sos, np.array([freq]), SR)[0] == pytest.approx(gain, abs=1e-9)
    x = sine(freq, 3, SR, -12)
    y = run(stereo(x), mod("peaking_eq", freq_hz=freq, gain_db=gain, q=q))
    settled = slice(SR, 3 * SR - 1000)
    assert amp_db(y[settled, 0]) - amp_db(x[settled]) == pytest.approx(gain, abs=0.1)


def test_eq_impulse_response_matches_design():
    sos = peaking_sos(800, -5, 1.4, SR)
    imp = np.zeros((SR, 1))
    imp[0, 0] = 1.0
    h = run(imp, mod("peaking_eq", freq_hz=800, gain_db=-5, q=1.4))[:, 0]
    f = np.fft.rfftfreq(h.size, 1 / SR)
    measured = 20 * np.log10(np.abs(np.fft.rfft(h)))
    pick = (f > 20) & (f < 20000)
    designed = response_db(sos, f[pick], SR)
    assert np.max(np.abs(measured[pick] - designed)) < 0.1


@pytest.mark.parametrize("kind,freq,gain", [("low", 120, -4), ("high", 9000, 3)])
def test_shelf_halfway_at_corner_and_full_gain_far_away(kind, freq, gain):
    sos = shelf_sos(kind, freq, gain, SR)
    assert response_db(sos, np.array([freq]), SR)[0] == pytest.approx(gain / 2, abs=1e-6)
    far = 20.0 if kind == "low" else 22000.0
    assert response_db(sos, np.array([far]), SR)[0] == pytest.approx(gain, abs=0.25)
    t = "low_shelf" if kind == "low" else "high_shelf"
    x = sine(freq, 3, SR, -12)
    y = run(stereo(x), mod(t, freq_hz=freq, gain_db=gain))
    settled = slice(SR, 3 * SR - 1000)
    assert amp_db(y[settled, 0]) - amp_db(x[settled]) == pytest.approx(gain / 2, abs=0.1)


def test_highpass_is_3db_down_at_cutoff_and_passes_above():
    for f, expect in [(80, -3.01), (1000, 0.0)]:
        x = sine(f, 3, SR, -6)
        y = run(stereo(x), mod("highpass", freq_hz=80, order=4))
        s = slice(SR, 3 * SR - 1000)
        assert amp_db(y[s, 0]) - amp_db(x[s]) == pytest.approx(expect, abs=0.1)


def test_dc_remove():
    x = sine(1000, 4, SR, -12) + 0.05
    y = run(stereo(x), mod("dc_remove"))
    assert abs(np.mean(y[2 * SR:, 0])) < 1e-4
    assert amp_db(y[2 * SR:, 0]) == pytest.approx(-12, abs=0.1)


def test_gain():
    x = stereo(sine(1000, 1, SR, -12))
    assert np.allclose(run(x, mod("gain", gain_db=-6)), x * db_to_amp(-6), atol=0, rtol=1e-12)


# ----------------------------------------------------------- dynamics
@pytest.mark.parametrize("level,thr,ratio", [(-6, -20, 4), (-10, -30, 2), (-3, -12, 10)])
def test_compressor_static_curve(level, thr, ratio):
    x = stereo(sine(1000, 3, SR, level))
    y = run(x, mod("compressor", threshold_db=thr, ratio=ratio, attack_ms=5, release_ms=300, knee_db=0))
    expected = thr + (level - thr) / ratio
    settled = slice(2 * SR, 3 * SR - 100)
    assert amp_db(y[settled, 0]) == pytest.approx(expected, abs=0.2)


def test_compressor_leaves_signal_below_threshold_alone():
    x = stereo(sine(1000, 2, SR, -30))
    y = run(x, mod("compressor", threshold_db=-20, ratio=4, attack_ms=5, release_ms=100, knee_db=0))
    assert np.max(np.abs(y - x)) < 1e-12


def test_compressor_makeup_and_mix():
    x = stereo(sine(1000, 3, SR, -30))
    y = run(x, mod("compressor", threshold_db=-20, ratio=4, attack_ms=5, release_ms=100, knee_db=0, makeup_db=6, mix=0.5))
    # below threshold: wet = x * 2 (approx), dry = x -> 1.5 x
    assert amp_db(y[SR:, 0]) - amp_db(x[SR:, 0]) == pytest.approx(20 * np.log10(0.5 * db_to_amp(6) + 0.5), abs=0.01)


def _burst_signal():
    t = np.arange(4 * SR) / SR
    low = db_to_amp(-12) * np.sin(2 * np.pi * 200 * t)
    gate = ((t % 0.5) < 0.1).astype(float)
    ess = db_to_amp(-10) * np.sin(2 * np.pi * 7000 * t) * gate
    return stereo(low + ess), low, ess, gate.astype(bool)


def test_deesser_reduces_sibilant_bursts_only():
    x, low, ess, gate = _burst_signal()
    y = run(x, mod("deesser", freq_hz=5000, threshold_db=-30, ratio=8, max_reduction_db=12))
    sos = signal.butter(8, 4000, "highpass", fs=SR, output="sos")
    hf_in = signal.sosfiltfilt(sos, x[:, 0])
    hf_out = signal.sosfiltfilt(sos, y[:, 0])
    reduction = amp_db(hf_in[gate]) - amp_db(hf_out[gate])
    assert reduction > 6
    lp = signal.butter(8, 1000, "lowpass", fs=SR, output="sos")
    low_change = amp_db(signal.sosfiltfilt(lp, y[:, 0])[SR:-SR]) - amp_db(signal.sosfiltfilt(lp, x[:, 0])[SR:-SR])
    assert abs(low_change) < 0.1


def test_limiter_respects_true_peak_ceiling():
    rng = np.random.default_rng(3)
    x = stereo(white_noise(4, SR, -8, 11), white_noise(4, SR, -8, 12))
    x[SR:SR + 50] *= 6.0  # sharp +6 dBFS transient
    assert measure_true_peak(x, SR, subblock_bounds(x.shape[0], SR)).true_peak_dbtp > 3
    for ceiling in (-1.0, -0.3, -2.0):
        y = run(x, mod("limiter", ceiling_dbtp=ceiling))
        tp = measure_true_peak(y, SR, subblock_bounds(y.shape[0], SR)).true_peak_dbtp
        assert tp <= ceiling + 1e-6
        # gain only ever goes down
        assert np.all(np.abs(y) <= np.abs(x) + 1e-15)
    del rng


def test_limiter_leaves_quiet_sections_untouched():
    quiet = sine(500, 2, SR, -20)
    loud = sine(500, 1, SR, 3)
    x = stereo(np.concatenate([quiet, loud, quiet]))
    y = run(x, mod("limiter", ceiling_dbtp=-1, release_ms=50))
    assert np.max(np.abs(y[: SR] - x[: SR])) == 0.0
    assert np.max(np.abs(y[-SR:] - x[-SR:])) < 1e-6


# ------------------------------------------------------------- stereo
def test_bass_mono_centres_low_end_and_keeps_highs():
    t = np.arange(4 * SR) / SR
    low_l = 0.3 * np.sin(2 * np.pi * 60 * t)
    low_r = 0.3 * np.sin(2 * np.pi * 60 * t + 2.0)  # wide / partly out of phase
    hi_l = 0.1 * np.sin(2 * np.pi * 2000 * t)
    hi_r = 0.1 * np.sin(2 * np.pi * 2000 * t + 1.0)
    x = stereo(low_l + hi_l, low_r + hi_r)
    b = subblock_bounds(x.shape[0], SR)
    assert measure_stereo(x, SR, b).low_band_correlation < 0.0
    y = run(x, mod("bass_mono", freq_hz=150, amount=1))
    assert measure_stereo(y, SR, b).low_band_correlation > 0.98
    hp = signal.butter(8, 1000, "highpass", fs=SR, output="sos")
    side_in = signal.sosfiltfilt(hp, x[:, 0] - x[:, 1])[SR:-SR]
    side_out = signal.sosfiltfilt(hp, y[:, 0] - y[:, 1])[SR:-SR]
    assert amp_db(side_out) - amp_db(side_in) == pytest.approx(0, abs=0.1)


def test_width_zero_is_mono():
    x = stereo(sine(300, 1, SR, -6), sine(300, 1, SR, -12, 1.0))
    y = run(x, mod("stereo_width", width=0))
    assert np.max(np.abs(y[:, 0] - y[:, 1])) < 1e-15


def test_mono_input_passes_stereo_tools():
    x = sine(100, 1, SR, -6)[:, None]
    assert np.array_equal(run(x, mod("bass_mono"), mod("stereo_width", width=1.5)), x)


# ------------------------------------------------------------- chains
def test_chain_validation_rejects_bad_input():
    with pytest.raises(ChainError):
        normalize_chain([{"type": "reverb"}])
    with pytest.raises(ChainError):
        normalize_chain([mod("peaking_eq", freq_hz=1000, gain_db=40, q=1)])
    with pytest.raises(ChainError):
        normalize_chain([mod("gain", gain_db=1, foo=2)])
    with pytest.raises(ChainError):
        normalize_chain([mod("gain", gain_db="loud")])
    with pytest.raises(ChainError):
        normalize_chain({"type": "gain"})


def test_chain_defaults_hash_and_determinism(music_like):
    c = normalize_chain([{"type": "peaking_eq", "params": {"freq_hz": 300, "gain_db": -3}}, {"type": "limiter"}])
    assert c[0]["params"]["q"] == 1.0 and c[1]["params"]["ceiling_dbtp"] == -1.0
    assert chain_hash(c) == chain_hash(normalize_chain(c))
    a, _ = render_chain(music_like, SR, c)
    b, _ = render_chain(music_like, SR, c)
    assert np.array_equal(a, b)


def test_frequency_above_nyquist_is_reported():
    x = stereo(sine(100, 0.5, 22050, -6))
    with pytest.raises(ChainError):
        render_chain(x, 22050, normalize_chain([mod("peaking_eq", freq_hz=15000, gain_db=-3, q=1)]))
