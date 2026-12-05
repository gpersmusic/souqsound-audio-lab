"""Reference comparison, on test mixes whose differences are known."""
from __future__ import annotations

import numpy as np
import pytest
from scipy import signal

from souqlab_dsp import analyze
from souqlab_dsp.audio_io import AudioBuffer
from souqlab_dsp.process import normalize_chain, render_chain
from souqlab_dsp.reference import compare

from test_diagnose import SR, base_mix


def rep(x):
    return analyze(AudioBuffer(samples=x, sample_rate=SR), include_waveform=False)


def regions(out):
    return {r["key"]: r for r in out["regions"]}


@pytest.fixture(scope="module")
def mix():
    return base_mix(1)


@pytest.fixture(scope="module")
def mix_rep(mix):
    return rep(mix)


def test_identical_files_compare_as_identical(mix_rep):
    out = compare(mix_rep, mix_rep)
    assert all(abs(r["difference_db"]) < 1e-9 for r in out["regions"] if r["measured"])
    assert out["suggested_chain"] == [] and out["loudness_gap_lu"] == 0


def test_level_alone_is_not_a_tonal_difference(mix, mix_rep):
    louder = rep(mix * 10 ** (6 / 20))
    out = compare(mix_rep, louder)
    assert abs(out["loudness_gap_lu"] - 6.0) < 0.05
    assert all(abs(r["difference_db"]) < 0.05 for r in out["regions"] if r["measured"])
    assert out["suggested_chain"] == []
    assert any("louder" in n for n in out["notes"])
    assert out["suggested_target_lufs"] == round(louder["loudness"]["integrated_lufs"], 1)


def test_brighter_mix_is_found_and_the_suggestion_moves_toward_the_reference(mix, mix_rep):
    shelf = normalize_chain([{"type": "high_shelf", "params": {"freq_hz": 6000, "gain_db": 5}}])
    bright, _ = render_chain(mix, SR, shelf)
    out = compare(rep(bright), mix_rep)
    r = regions(out)
    assert r["high"]["difference_db"] >= 3.0 and r["air"]["difference_db"] >= 3.0
    assert r["high"]["noticeable"] and r["high"]["verdict"] == "more than the reference"
    assert abs(r["mid"]["difference_db"]) < 1.5
    cuts = [m for m in out["suggested_chain"] if m["source"] in ("reference:high", "reference:air")]
    assert cuts and all(m["params"]["gain_db"] < 0 for m in cuts)
    # applying the full-strength suggestion brings the mix closer
    full = compare(rep(bright), mix_rep, match_amount=1.0)
    fixed, _ = render_chain(bright, SR, normalize_chain(full["suggested_chain"]))
    after = compare(rep(fixed), mix_rep)
    err = lambda o: sum(abs(x["difference_db"]) for x in o["regions"] if x["measured"])  # noqa: E731
    assert err(after) < 0.5 * err(out)


def test_wider_reference(mix, mix_rep):
    m, s = (mix[:, 0] + mix[:, 1]) / 2, (mix[:, 0] - mix[:, 1]) / 2
    wide = np.stack([m + 2.5 * s, m - 2.5 * s], axis=1)
    out = compare(mix_rep, rep(wide))
    r = regions(out)
    assert r["mid"]["width"]["difference_db"] < -6  # the mix is narrower than the reference
    sm = {x["label"]: x for x in out["metrics"]["stereo"]}["Side to mid"]
    assert sm["difference"] < -6


def test_band_limited_reference_is_compared_only_where_both_have_content(mix, mix_rep):
    lossy = signal.sosfiltfilt(signal.butter(12, 14000, "lowpass", fs=SR, output="sos"), mix, axis=0)
    out = compare(mix_rep, rep(lossy))
    assert out["compared_up_to_hz"] <= 15000
    assert not regions(out)["air"]["measured"] or regions(out)["air"]["range_hz"][0] < out["compared_up_to_hz"]
    assert any("no content" in n for n in out["notes"])
    assert not any(m["source"] == "reference:air" for m in out["suggested_chain"])


def test_unmeasurable_files_are_refused(mix_rep):
    silent = rep(np.zeros((SR * 3, 2)))
    with pytest.raises(ValueError):
        compare(mix_rep, silent)
