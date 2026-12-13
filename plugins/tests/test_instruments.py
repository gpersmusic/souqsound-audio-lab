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


# --- SouqSound Beats ---------------------------------------------------------------
KICK, BASS808, SNARE, CLAP, HAT, OPENHAT, DOUM, TAK, BENDIR, RIQ = 36, 37, 38, 39, 42, 46, 47, 48, 50, 51
FREE_KIT = 9  # preset without a groove, equal temperament on C


def beatseq(tmp: Path, hits, total=3.0, preset=FREE_KIT, *over):
    out = tmp / "beats.f64"
    ev = ",".join(f"{t}:{n}:{v}" for t, n, v in hits)
    j = json.loads(cli("beatseq", out, SR, preset, total, ev, *over))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


def groove(tmp: Path, preset, bpm, seconds, *over):
    out = tmp / "groove.f64"
    j = json.loads(cli("beats", out, SR, preset, bpm, seconds, *over))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


def f0_low(x: np.ndarray, start: float, end: float) -> float:
    """Fundamental of a bass (25..200 Hz) by autocorrelation."""
    y = x[int(start * SR):int(end * SR)].mean(axis=1)
    y = y - y.mean()
    n = len(y)
    ac = np.fft.irfft(np.abs(np.fft.rfft(y, 2 * n)) ** 2)[:n]
    lo, hi = SR // 200, SR // 25
    k = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[k - 1], ac[k], ac[k + 1]
    return SR / (k + 0.5 * (a - c) / (a - 2 * b + c))


def centroid(x: np.ndarray) -> float:
    y = x[: SR // 2].mean(axis=1)
    s = np.abs(np.fft.rfft(y))
    f = np.fft.rfftfreq(len(y), 1 / SR)
    return float((s * f).sum() / s.sum())


@pytest.mark.parametrize("note", [KICK, BASS808, SNARE, CLAP, HAT, OPENHAT, DOUM, TAK, BENDIR, RIQ, 26])
def test_beats_pads_are_clean_and_end(tmp_path, note):
    y, j = beatseq(tmp_path, [(0, note, 1.0)], total=3.5)
    assert np.isfinite(y).all()
    assert 0.05 < np.abs(y).max() < 1.0
    assert np.abs(y[-SR // 4:]).max() < 1e-3
    assert j["active"] == 0


def test_darbuka_doum_is_low_and_tak_is_high(tmp_path):
    doum, _ = beatseq(tmp_path, [(0, DOUM, 1.0)], total=1.0)
    tak, _ = beatseq(tmp_path, [(0, TAK, 1.0)], total=1.0)
    assert centroid(doum) < 600 < 1500 < centroid(tak)


@pytest.mark.parametrize("note,maqam,tonic,tune,expected", [
    (26, EQUAL, 0, 0, 26), (28, RAST, 0, 0, 27.5), (26, BAYATI, 2, 0, 26), (24, EQUAL, 0, 3, 27)])
def test_808_plays_in_tune(tmp_path, note, maqam, tonic, tune, expected):
    """The 808 under the drums sits on the maqam's notes, quarter tones included."""
    y, _ = beatseq(tmp_path, [(0, note, 1.0)], 1.0, FREE_KIT, maqam, tonic, tune, 0.8)
    assert abs(cents(f0_low(y, 0.1, 0.7), midi_hz(expected))) < 5


def test_808_slides_to_the_next_note(tmp_path):
    """A note on a sounding 808 glides there and stays."""
    y, _ = beatseq(tmp_path, [(0, 26, 1.0), (0.6, 33, 1.0)], 1.6, 7, EQUAL, 2, 0, 0.9)
    assert abs(cents(f0_low(y, 0.9, 1.5), midi_hz(33))) < 5


@pytest.mark.parametrize("preset", range(10))
def test_beats_presets_stay_below_full_scale(tmp_path, preset):
    y, j = groove(tmp_path, preset, 128, 4.0)
    assert np.isfinite(y).all()
    assert np.abs(y).max() < 1.0
    if preset != FREE_KIT:
        assert np.abs(y).max() > 0.1
        assert j["steps"] == int(4.0 * 128 / 60 * 4) + 1 or j["steps"] == int(4.0 * 128 / 60 * 4)


def test_groove_starts_on_the_first_beat_and_follows_the_tempo(tmp_path):
    y, j = groove(tmp_path, 0, 120, 2.0, 1, 0, 0)  # maqsoum: kick + doum on steps 0 and 8
    lows = np.abs(y.mean(axis=1))
    assert lows[: SR // 50].max() > 0.1
    # step 8 at 120 bpm is 1.0 s: quiet just before, loud just after
    assert lows[int(1.005 * SR):int(1.03 * SR)].max() > 3 * lows[int(0.97 * SR):int(0.999 * SR)].max()
    assert j["steps"] == 16


def test_swing_delays_the_off_sixteenths(tmp_path):
    """Mahraganat's riq plays every sixteenth: with swing the odd ones come a third of a step later."""
    straight, _ = groove(tmp_path, 8, 120, 1.0, 8, 0.0, 0)
    swung, _ = groove(tmp_path, 8, 120, 1.0, 8, 1.0, 0)
    step = int(0.125 * SR)
    assert np.allclose(straight[:step], swung[:step])

    def highs(x, a, b):
        s = np.abs(np.fft.rfft(x[a:b].mean(axis=1)))
        f = np.fft.rfftfreq(b - a, 1 / SR)
        return s[f > 5000].sum()
    early = (step + 200, step + step // 3 - 200)
    assert highs(swung, *early) < 0.6 * highs(straight, *early)


# --- SouqSound Strings -------------------------------------------------------------
OUD, QANUN, SAZ, GUITAR = 0, 1, 2, 3


def strings(tmp: Path, model, maqam, tonic, notes, held=1.0, total=1.6, tone=0.5, tremolo=0.0):
    out = tmp / "strings.f64"
    j = json.loads(cli("strings", out, SR, model, maqam, tonic, ",".join(map(str, notes)), held, total, tone, tremolo))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


@pytest.mark.parametrize("model", [OUD, QANUN, SAZ, GUITAR])
@pytest.mark.parametrize("maqam,tonic,note,offset", [(EQUAL, 0, 57, 0), (EQUAL, 0, 76, 0), (RAST, 0, 64, -50), (BAYATI, 2, 64, -50), (SIKAH, 4, 64, -50)])
def test_strings_play_in_tune(tmp_path, model, maqam, tonic, note, offset):
    """Each plucked string rings at the key's pitch, a quarter tone lower on the maqam's half-flat keys."""
    y, _ = strings(tmp_path, model, maqam, tonic, [note])
    assert abs(cents(f0(y), midi_hz(note + offset / 100))) < 5


@pytest.mark.parametrize("model", [OUD, QANUN, SAZ, GUITAR])
def test_strings_are_clean_and_notes_end(tmp_path, model):
    y, j = strings(tmp_path, model, RAST, 0, [48, 55, 60, 64, 67, 72], held=1.0, total=3.5, tone=1.0)
    assert np.isfinite(y).all()
    assert 0.05 < np.abs(y).max() < 1.0
    assert np.abs(y[-SR // 4:]).max() < 1e-3
    assert j["active"] == 0


@pytest.mark.parametrize("model", [OUD, QANUN])
def test_tremolo_strikes_the_held_note_again(tmp_path, model):
    """Tremolo keeps a held note alive with fast strokes at 6..18 per second."""
    still, _ = strings(tmp_path, model, EQUAL, 0, [62], held=1.5, total=1.5, tremolo=0.0)
    trem, _ = strings(tmp_path, model, EQUAL, 0, [62], held=1.5, total=1.5, tremolo=0.5)  # 12 strokes/s

    def rms(x):
        return np.sqrt((x[int(1.0 * SR):int(1.5 * SR)] ** 2).mean())
    assert rms(trem) > 2 * rms(still)
    env = np.abs(trem[int(0.3 * SR):int(1.5 * SR)].mean(axis=1))
    env = np.convolve(env, np.ones(240) / 240, mode="same")[::48]  # 1 kHz envelope
    spec = np.abs(np.fft.rfft(env - env.mean()))
    f = np.fft.rfftfreq(len(env), 1 / 1000)
    band = (f > 3) & (f < 30)
    assert abs(f[band][np.argmax(spec[band])] - 12.0) < 1.5


def test_strings_brightness_adds_highs(tmp_path):
    def highs(tone):
        y, _ = strings(tmp_path, OUD, EQUAL, 0, [57], tone=tone)
        s = np.abs(np.fft.rfft(y[: SR // 2, 0])) ** 2
        f = np.fft.rfftfreq(SR // 2, 1 / SR)
        return s[f > 2000].sum() / s.sum()
    assert highs(1.0) > 1.5 * highs(0.1)


def test_qanun_rings_longer_than_the_guitar(tmp_path):
    def tail(model):
        y, _ = strings(tmp_path, model, EQUAL, 0, [57], held=3.0, total=3.0)
        return np.sqrt((y[int(2.5 * SR):] ** 2).mean()) / np.sqrt((y[: SR // 2] ** 2).mean())
    assert tail(QANUN) > tail(GUITAR)
