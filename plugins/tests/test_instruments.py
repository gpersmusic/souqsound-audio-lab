"""SouqSound instruments: tuning (maqam quarter tones), clean output, notes that end.

    SOUQ_DSP_CLI=plugins/build/souq_dsp_cli python -m pytest plugins/tests/test_instruments.py
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

CLI = os.environ.get("SOUQ_DSP_CLI") or shutil.which("souq_dsp_cli")
pytestmark = pytest.mark.skipif(not CLI, reason="souq_dsp_cli not built (set SOUQ_DSP_CLI)")
SR = 48000
EQUAL, RAST, BAYATI, SABA, SIKAH, HIJAZ = 0, 1, 2, 3, 4, 5
ORGAN, EPIANO, LEAD, ACCORDION = 0, 1, 2, 3


def cli(*args) -> str:
    return subprocess.run([CLI, *map(str, args)], check=True, capture_output=True, text=True).stdout


def keys(tmp: Path, model, maqam, tonic, notes, held=1.0, total=1.6, tone=0.5, vibrato=0.0):
    out = tmp / "keys.f64"
    j = json.loads(cli("keys", out, SR, model, maqam, tonic, ",".join(map(str, notes)), held, total, tone, vibrato))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


def f0(x: np.ndarray, start=0.25, end=0.9) -> float:
    """Fundamental by autocorrelation with parabolic interpolation (mono mix)."""
    y = x[int(start * SR):int(end * SR)].mean(axis=1)
    y = y - y.mean()
    n = len(y)
    spec = np.fft.rfft(y, 2 * n)
    ac = np.fft.irfft(np.abs(spec) ** 2)[:n]
    lo, hi = SR // 1200, SR // 70
    k = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[k - 1], ac[k], ac[k + 1]
    return SR / (k + 0.5 * (a - c) / (a - 2 * b + c))


def cents(f, ref):
    return 1200 * np.log2(f / ref)


def midi_hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)


@pytest.mark.parametrize("maqam,tonic,note,offset", [
    (RAST, 0, 64, -50), (RAST, 0, 71, -50), (RAST, 0, 67, 0), (RAST, 0, 62, 0),
    (BAYATI, 2, 64, -50), (BAYATI, 2, 65, 0), (SABA, 2, 64, -50),
    (SIKAH, 4, 64, -50), (HIJAZ, 2, 66, 0), (EQUAL, 0, 64, 0)])
def test_maqam_table(maqam, tonic, note, offset):
    j = json.loads(cli("maqam", maqam, tonic, note))
    assert j["cents"] == offset
    assert j["hz"] == pytest.approx(midi_hz(note + offset / 100), rel=1e-5)


@pytest.mark.parametrize("model", [EPIANO, LEAD])
@pytest.mark.parametrize("maqam,tonic,note,offset", [(EQUAL, 0, 64, 0), (RAST, 0, 64, -50), (BAYATI, 2, 64, -50), (RAST, 0, 60, 0)])
def test_keys_play_in_tune(tmp_path, model, maqam, tonic, note, offset):
    """The played pitch is the key's pitch, a quarter tone lower on the maqam's half-flat keys."""
    y, _ = keys(tmp_path, model, maqam, tonic, [note])
    assert abs(cents(f0(y), midi_hz(note + offset / 100))) < 5


@pytest.mark.parametrize("model", [ORGAN, ACCORDION])
def test_keys_with_a_lower_octave_play_in_tune(tmp_path, model):
    """The organ's 16' drawbar and the accordion's low reed sit an octave below: the period doubles."""
    y, _ = keys(tmp_path, model, RAST, 0, [64])
    assert abs(cents(f0(y), midi_hz(63.5) / 2)) < 5


@pytest.mark.parametrize("model", [ORGAN, EPIANO, LEAD, ACCORDION])
def test_keys_are_clean_and_notes_end(tmp_path, model):
    """A six-note chord stays below full scale, has no NaN, and is silent after its release."""
    y, j = keys(tmp_path, model, RAST, 0, [48, 55, 60, 64, 67, 72], held=1.0, total=3.5, tone=1.0)
    assert np.isfinite(y).all()
    assert np.abs(y).max() < 1.0
    assert np.abs(y).max() > 0.02
    assert np.abs(y[-SR // 4:]).max() < 1e-3
    assert j["active"] == 0


def test_lead_glides_between_legato_notes(tmp_path):
    """The mono lead plays the last key held; with glide it moves there smoothly."""
    y, _ = keys(tmp_path, LEAD, EQUAL, 0, [60, 67], held=1.0, total=1.2)
    assert abs(cents(f0(y, 0.5, 0.95), midi_hz(67))) < 5


def test_brightness_adds_highs(tmp_path):
    def highs(tone):
        y, _ = keys(tmp_path, LEAD, EQUAL, 0, [57], tone=tone)
        s = np.abs(np.fft.rfft(y[SR // 4: SR, 0]))
        f = np.fft.rfftfreq(SR - SR // 4, 1 / SR)
        return s[f > 3000].sum() / s.sum()
    assert highs(1.0) > 1.5 * highs(0.1)
