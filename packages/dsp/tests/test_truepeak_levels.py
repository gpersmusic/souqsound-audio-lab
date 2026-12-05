import numpy as np
import pytest

from signals import db_to_amp, fade, sine, stereo, white_noise
from souqlab_dsp import truepeak
from souqlab_dsp.levels import measure_levels
from souqlab_dsp.loudness import subblock_bounds
from souqlab_dsp.truepeak import measure_true_peak


def tp(x, sr):
    return measure_true_peak(x, sr, subblock_bounds(len(x), sr))


def test_intersample_peak_quarter_rate_sine():
    """fs/4 sine at 45 degrees: every sample is at 0.707 (-3.01 dBFS) but the
    waveform reaches 1.0 between samples, i.e. 0 dBTP."""
    sr = 44100
    x = fade(sine(sr / 4, 5, sr, 0.0, np.pi / 4), sr, 0.1)
    res = tp(stereo(x), sr)
    lv = measure_levels(stereo(x), subblock_bounds(len(x), sr))
    assert lv.sample_peak_dbfs == pytest.approx(-3.01, abs=0.01)
    assert res.true_peak_dbtp == pytest.approx(0.0, abs=0.05)


@pytest.mark.parametrize("sr", [44100, 48000, 88200, 96000, 192000])
@pytest.mark.parametrize("level", [-6.0, -1.0, -20.0])
def test_sine_true_peak_equals_level(sr, level):
    x = fade(sine(997, 3, sr, level), sr)
    assert tp(stereo(x), sr).true_peak_dbtp == pytest.approx(level, abs=0.05)


def test_oversampling_factor_by_rate():
    assert truepeak.oversampling_factor(44100) == 4
    assert truepeak.oversampling_factor(48000) == 4
    assert truepeak.oversampling_factor(96000) == 2
    assert truepeak.oversampling_factor(192000) == 1


def test_high_frequency_sine_near_nyquist_is_not_underread():
    sr = 48000
    # 18 kHz with an awkward phase: sample peak underreads; true peak must be within 0.2 dB
    x = fade(sine(18000, 3, sr, -3.0, 0.3), sr)
    lv = measure_levels(stereo(x), subblock_bounds(len(x), sr))
    res = tp(stereo(x), sr).true_peak_dbtp
    assert res >= lv.sample_peak_dbfs
    assert res == pytest.approx(-3.0, abs=0.2)


def test_chunking_does_not_change_result(monkeypatch):
    sr = 48000
    x = stereo(white_noise(6, sr, -12, 11), white_noise(6, sr, -14, 12))
    whole = tp(x, sr)
    monkeypatch.setattr(truepeak, "CHUNK_FRAMES", 1000)
    chunked = tp(x, sr)
    assert chunked.true_peak_dbtp == pytest.approx(whole.true_peak_dbtp, abs=1e-9)
    assert np.allclose(chunked.block_true_peak_linear, whole.block_true_peak_linear, atol=1e-12)


def test_rms_and_crest_of_sine_and_square():
    sr = 48000
    s = sine(1000, 2, sr, 0.0)
    lv = measure_levels(stereo(s), subblock_bounds(len(s), sr))
    assert lv.rms_dbfs == pytest.approx(-3.01, abs=0.01)
    assert lv.crest_factor_db == pytest.approx(3.01, abs=0.01)
    sq = np.sign(sine(100, 2, sr, 0.0, 0.1)) * db_to_amp(-6)
    lv = measure_levels(stereo(sq), subblock_bounds(len(sq), sr))
    assert lv.rms_dbfs == pytest.approx(-6.0, abs=0.01)
    assert lv.crest_factor_db == pytest.approx(0.0, abs=0.01)


def test_dc_offset():
    sr = 48000
    x = sine(1000, 2, sr, -20) + 0.01
    lv = measure_levels(stereo(x, sine(1000, 2, sr, -20)), subblock_bounds(len(x), sr))
    assert lv.dc_offset_dbfs[0] == pytest.approx(-40.0, abs=0.05)
    assert lv.dc_offset_dbfs[1] is None or lv.dc_offset_dbfs[1] < -100
