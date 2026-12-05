"""Exports are re-opened and match the audio they were made from."""

import numpy as np
import pytest

from souqlab_dsp.export import ExportError, quantize, verify_export, write_export

from signals import pink_noise, sine, stereo

SR = 44100


@pytest.fixture
def mix():
    x = stereo(pink_noise(6, SR, -18, 1), pink_noise(6, SR, -18, 2))
    return x / np.max(np.abs(x)) * 0.9


@pytest.mark.parametrize("fmt", ["wav32f", "wav24", "wav16", "flac24", "flac16", "mp3_320"])
def test_every_format_verifies(tmp_path, mix, fmt):
    ext = "mp3" if fmt.startswith("mp3") else ("flac" if fmt.startswith("flac") else "wav")
    exp = write_export(mix, SR, fmt, tmp_path / f"out.{ext}")
    v = verify_export(mix, SR, exp)
    assert v["passed"], v


def test_dither_is_tpdf_and_bounded():
    x = sine(1000, 1, SR, -60)
    y = quantize(x, 16, seed=1)
    lsb = 2.0 ** -15
    assert np.max(np.abs(y - x)) <= 1.5 * lsb
    assert np.allclose(y * 2**15, np.round(y * 2**15))
    # dither decorrelates the error from a very quiet signal
    e = y - x
    assert abs(np.corrcoef(e, x)[0, 1]) < 0.05
    assert np.array_equal(quantize(x, 16, seed=1), y)


def test_peaks_above_full_scale_are_refused_for_fixed_point(tmp_path, mix):
    hot = mix * 1.5
    for fmt, ext in (("wav24", "wav"), ("wav16", "wav"), ("flac24", "flac"), ("mp3_320", "mp3")):
        with pytest.raises(ExportError) as e:
            write_export(hot, SR, fmt, tmp_path / f"o.{ext}")
        assert e.value.code == "over_full_scale"
    # float keeps them
    exp = write_export(hot, SR, "wav32f", tmp_path / "f.wav")
    assert verify_export(hot, SR, exp)["passed"]


def test_corrupted_export_fails_verification(tmp_path, mix):
    exp = write_export(mix, SR, "wav24", tmp_path / "a.wav")
    other = mix.copy()
    other[1000:1100] *= 0.5
    assert not verify_export(other, SR, exp)["passed"]
