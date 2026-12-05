"""Loudness against EBU Tech 3341 / 3342 cases and an independent implementation."""

import numpy as np
import pyloudnorm
import pytest

from signals import pink_noise, sequence, sine, stereo, white_noise
from souqlab_dsp.loudness import measure_loudness

SR_LIST = [44100, 48000, 96000]


# EBU Tech 3341 (v4) minimum-requirement cases. Stereo 1 kHz sine, levels in dBFS
# peak. Expected integrated loudness and tolerance +/-0.1 LU.
EBU_3341 = [
    ("case1", [(20, -23.0)], -23.0),
    ("case2", [(20, -33.0)], -33.0),
    ("case3", [(10, -36.0), (60, -23.0), (10, -36.0)], -23.0),
    ("case4", [(10, -72.0), (10, -36.0), (60, -23.0), (10, -36.0), (10, -72.0)], -23.0),
    ("case5", [(20, -26.0), (20.1, -20.0), (20, -26.0)], -23.0),
]


@pytest.mark.parametrize("sr", SR_LIST)
@pytest.mark.parametrize("name,parts,expected", EBU_3341, ids=[c[0] for c in EBU_3341])
def test_ebu_3341_integrated(sr, name, parts, expected):
    x = sequence(parts, sr)
    res = measure_loudness(stereo(x), sr)
    assert res.integrated_lufs == pytest.approx(expected, abs=0.1)


def test_ebu_3341_momentary_and_short_term_constant_signal():
    sr = 48000
    res = measure_loudness(stereo(sine(1000, 20, sr, -23.0)), sr)
    assert np.allclose(res.momentary_lufs, -23.0, atol=0.1)
    assert np.allclose(res.short_term_lufs, -23.0, atol=0.1)


# EBU Tech 3342 LRA cases: expected LRA +/-1 LU
EBU_3342 = [
    ("case1", [(20, -20.0), (20, -30.0)], 10.0),
    ("case2", [(20, -20.0), (20, -15.0)], 5.0),
    ("case3", [(20, -40.0), (20, -20.0)], 20.0),
    ("case4", [(20, -50.0), (20, -35.0), (20, -20.0), (20, -35.0), (20, -50.0)], 15.0),
]


@pytest.mark.parametrize("name,parts,expected", EBU_3342, ids=[c[0] for c in EBU_3342])
def test_ebu_3342_loudness_range(name, parts, expected):
    sr = 48000
    res = measure_loudness(stereo(sequence(parts, sr)), sr)
    assert res.loudness_range_lu == pytest.approx(expected, abs=1.0)


def test_mono_sine_reads_3_lu_below_identical_stereo():
    sr = 48000
    x = sine(1000, 10, sr, -20.0)
    mono = measure_loudness(x[:, None], sr).integrated_lufs
    st = measure_loudness(stereo(x), sr).integrated_lufs
    assert st - mono == pytest.approx(10 * np.log10(2), abs=0.01)


@pytest.mark.parametrize("sr", SR_LIST)
@pytest.mark.parametrize("kind", ["white", "pink", "mixed"])
def test_matches_pyloudnorm(sr, kind):
    """Independent BS.1770 implementation must agree within 0.05 LU."""
    if kind == "white":
        x = stereo(white_noise(15, sr, -20, 1), white_noise(15, sr, -24, 2))
    elif kind == "pink":
        x = stereo(pink_noise(15, sr, -18, 3), pink_noise(15, sr, -18, 4))
    else:
        a = pink_noise(15, sr, -16, 5) * (0.5 + 0.5 * np.sin(np.linspace(0, 12, 15 * sr)))
        x = stereo(a + sine(60, 15, sr, -12), a * 0.7 + white_noise(15, sr, -30, 6))
    ours = measure_loudness(x, sr).integrated_lufs
    ref = pyloudnorm.Meter(sr).integrated_loudness(x)
    assert ours == pytest.approx(ref, abs=0.05)


def test_silence_has_no_integrated_loudness():
    res = measure_loudness(np.zeros((48000 * 5, 2)), 48000)
    assert res.integrated_lufs is None
    assert res.loudness_range_lu is None


def test_too_short_for_a_block():
    res = measure_loudness(stereo(sine(1000, 0.3, 48000, -10)), 48000)
    assert res.integrated_lufs is None
