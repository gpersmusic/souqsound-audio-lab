import numpy as np
import pytest
from scipy import signal

from signals import fade, impulse, pink_noise, sine, stereo, white_noise
from souqlab_dsp.defects import detect_clipping, detect_silence, top_peak_events
from souqlab_dsp.levels import measure_levels
from souqlab_dsp.loudness import subblock_bounds
from souqlab_dsp.spectrum import measure_spectrum, welch_psd
from souqlab_dsp.stereo import measure_stereo
from souqlab_dsp.truepeak import measure_true_peak


def test_streaming_welch_matches_scipy():
    sr = 48000
    x = white_noise(5, sr, -10, 1) + sine(440, 5, sr, -6)
    f, p, _ = welch_psd(x, sr, 8192)
    f2, p2 = signal.welch(x, sr, window="hann", nperseg=8192, noverlap=4096, detrend=False)
    assert np.allclose(f, f2)
    assert np.allclose(p, p2, rtol=1e-10, atol=1e-20)


@pytest.mark.parametrize("freq", [100.0, 1000.0, 5000.0])
def test_sine_band_level(freq):
    sr = 48000
    x = stereo(sine(freq, 10, sr, 0.0))
    spec = measure_spectrum(x, sr)
    centers = np.array(spec.band_centers_hz)
    i = int(np.argmin(np.abs(np.log2(centers / freq))))
    assert spec.band_levels_dbfs[i] == pytest.approx(-3.01, abs=0.15)
    # bands one octave away hold essentially nothing
    far = [lv for c, lv in zip(centers, spec.band_levels_dbfs) if abs(np.log2(c / freq)) > 1]
    assert max(v for v in far if v is not None) < -60


def test_pink_noise_is_flat_in_fractional_octaves():
    sr = 48000
    x = stereo(pink_noise(30, sr, -20, 7), pink_noise(30, sr, -20, 8))
    spec = measure_spectrum(x, sr)
    c = np.array(spec.band_centers_hz)
    lv = np.array([v for v in spec.band_levels_dbfs], dtype=float)
    sel = (c > 100) & (c < 10000)
    assert np.ptp(lv[sel]) < 2.0


def test_white_noise_tonal_balance_follows_bandwidth():
    sr = 48000
    x = stereo(white_noise(20, sr, -20, 9), white_noise(20, sr, -20, 10))
    tb = measure_spectrum(x, sr).tonal_balance
    # air band (6-20 kHz) holds 14000/19980 of 20-20k energy
    assert tb["air"]["share_db"] == pytest.approx(10 * np.log10(14000 / 19980), abs=0.2)
    assert tb["mid"]["share_db"] == pytest.approx(10 * np.log10(1500 / 19980), abs=0.2)


def st(x, sr):
    return measure_stereo(x, sr, subblock_bounds(len(x), sr))


def test_identical_channels():
    sr = 48000
    a = pink_noise(5, sr, -20, 1)
    r = st(stereo(a), sr)
    assert r.correlation == pytest.approx(1.0, abs=1e-9)
    assert r.mono_fold_down_db == pytest.approx(0.0, abs=1e-6)
    assert r.balance_db == pytest.approx(0.0, abs=1e-9)
    assert r.side_to_mid_db is None


def test_polarity_inverted_channels():
    sr = 48000
    a = pink_noise(5, sr, -20, 1)
    r = st(stereo(a, -a), sr)
    assert r.correlation == pytest.approx(-1.0, abs=1e-9)
    assert r.negative_correlation_share == pytest.approx(1.0)
    assert r.mono_fold_down_db is None  # complete cancellation


def test_uncorrelated_channels():
    sr = 48000
    r = st(stereo(white_noise(20, sr, -20, 1), white_noise(20, sr, -20, 2)), sr)
    assert abs(r.correlation) < 0.01
    assert r.mono_fold_down_db == pytest.approx(-3.01, abs=0.05)
    assert r.side_to_mid_db == pytest.approx(0.0, abs=0.1)


def test_balance():
    sr = 48000
    a = pink_noise(5, sr, -20, 3)
    assert st(stereo(a, a * 0.5), sr).balance_db == pytest.approx(6.02, abs=0.01)


def test_low_band_phase_problem_detected_while_highs_are_fine():
    sr = 48000
    bass = sine(50, 10, sr, -6)
    highs = white_noise(10, sr, -30, 4)
    b, a = signal.butter(4, 1000, "highpass", fs=sr)
    highs = signal.lfilter(b, a, highs)
    r = st(stereo(bass + highs, -bass + highs), sr)
    assert r.low_band_correlation < -0.9


def test_clipping_runs():
    sr = 48000
    x = sine(100, 2, sr, -6)
    x[1000:1010] = 1.0  # 10-sample run
    x[5000:5002] = 1.0  # 2-sample run, below the 3-sample minimum
    x[9000:9003] = -1.0  # 3-sample run
    res = detect_clipping(stereo(x, sine(100, 2, sr, -6)), sr)
    assert res.event_count == 2
    assert res.clipped_samples == 13
    assert res.events[0].start_seconds == pytest.approx(1000 / sr)


def test_silence_detection():
    sr = 48000
    tone = sine(440, 3, sr, -10)
    x = np.concatenate([np.zeros(2 * sr), tone, np.zeros(sr), tone, np.zeros(3 * sr)])
    b = subblock_bounds(len(x), sr)
    lv = measure_levels(stereo(x), b)
    res = detect_silence(lv.subblock_power, b, sr, len(x), 1.0)
    assert res.leading_seconds == pytest.approx(2.0, abs=0.1)
    assert res.trailing_seconds == pytest.approx(3.0, abs=0.1)
    assert len(res.internal) == 1
    assert res.internal[0].start_seconds == pytest.approx(5.0, abs=0.1)
    assert res.internal[0].end_seconds == pytest.approx(6.0, abs=0.1)


def test_impulse_peak_event_located():
    sr = 48000
    x = impulse(10, sr, 6.25, 0.5) + white_noise(10, sr, -60, 1)
    b = subblock_bounds(len(x), sr)
    tpr = measure_true_peak(stereo(x), sr, b)
    ev = top_peak_events(tpr.block_true_peak_linear, count=1)
    assert ev[0]["time_seconds"] == pytest.approx(6.2, abs=0.1)
    assert ev[0]["true_peak_dbtp"] == pytest.approx(-6.02, abs=0.1)
