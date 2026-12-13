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


# --- SouqSound Chop ----------------------------------------------------------------
PADS_MODE, KEYS_MODE = 0, 1
ONSETS, GRID4, GRID8, GRID16 = 0, 1, 2, 3


def voiced(f0_hz: float, formant: float, seconds: float, sr: int = SR) -> np.ndarray:
    """A vowel-like sound: a pulse train through one resonance (the formant)."""
    n = int(seconds * sr)
    x = np.zeros(n)
    x[(np.arange(0, n, sr / f0_hz)).astype(int)] = 1.0
    r, w = np.exp(-np.pi * 120 / sr), 2 * np.pi * formant / sr
    a1, a2 = -2 * r * np.cos(w), r * r
    y = np.zeros(n)
    for i in range(n):
        y[i] = x[i] - a1 * (y[i - 1] if i else 0) - a2 * (y[i - 2] if i > 1 else 0)
    return 0.5 * y / np.abs(y).max()


def plucks(times, seconds=2.2) -> np.ndarray:
    n = int(seconds * SR)
    t = np.arange(n) / SR
    y = np.zeros(n)
    for k, t0 in enumerate(times):
        m = t >= t0
        y[m] += 0.6 * np.sin(2 * np.pi * (150 + 70 * k) * (t[m] - t0)) * np.exp(-(t[m] - t0) / 0.08)
    return y


def chop(tmp: Path, src: np.ndarray, mode, formant, slicing, events, total, sens=0.5, edit=None):
    inp, out = tmp / "src.f64", tmp / "chop.f64"
    src.astype("<f8").tofile(inp)
    extra = list(edit) if edit else []
    j = json.loads(cli("chop", inp, SR, 1, out, SR, mode, formant, slicing, sens, total, events, *extra))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


def peak_formant(x: np.ndarray, lo=300, hi=3000) -> float:
    """Frequency of the spectral envelope's peak (harmonics smoothed over 300 Hz)."""
    y = x[int(0.1 * SR):int(0.6 * SR)].mean(axis=1)
    s = np.abs(np.fft.rfft(y * np.hanning(len(y))))
    f = np.fft.rfftfreq(len(y), 1 / SR)
    width = int(300 / (f[1] - f[0]))
    env = np.convolve(s, np.ones(width) / width, mode="same")
    band = (f > lo) & (f < hi)
    return float(f[band][np.argmax(env[band])])


def test_chop_finds_the_attacks(tmp_path):
    times = [0.0, 0.3, 0.55, 0.9, 1.2, 1.6]
    _, j = chop(tmp_path, plucks(times), PADS_MODE, 1, ONSETS, "0:36:0.1", 0.2)
    starts = np.array(j["slices"]) / SR
    assert len(starts) == len(times)
    assert np.abs(starts - np.array(times)).max() < 0.015


@pytest.mark.parametrize("slicing,n", [(GRID4, 4), (GRID8, 8), (GRID16, 16)])
def test_chop_grid_cuts_equal_parts(tmp_path, slicing, n):
    src = plucks([0.0], seconds=1.6)
    _, j = chop(tmp_path, src, PADS_MODE, 1, slicing, "0:36:0.1", 0.2)
    assert j["slices"] == [len(src) * i // n for i in range(n)]


@pytest.mark.parametrize("formant", [0, 1])
def test_chop_pads_play_their_slice(tmp_path, formant):
    """Pad 3 (MIDI 39) plays the fourth slice: its attack, at the slice's own pitch."""
    times = [0.0, 0.3, 0.55, 0.9, 1.2, 1.6]
    src = plucks(times)
    y, j = chop(tmp_path, src, PADS_MODE, formant, ONSETS, "0.1:39:0.5", 0.8)
    start = j["slices"][3]
    got = y[int(0.1 * SR): int(0.1 * SR) + int(0.2 * SR)].mean(axis=1)
    ref = src[start: start + len(got)]
    corr = np.dot(got, ref) / np.sqrt(np.dot(got, got) * np.dot(ref, ref))
    assert corr > 0.8
    assert np.abs(y[int(0.75 * SR):]).max() < 1e-3  # one-shot: it ends with its slice
    assert j["active"] == 0


@pytest.mark.parametrize("formant", [0, 1])
@pytest.mark.parametrize("note,maqam,tonic,expected", [(67, EQUAL, 0, 7), (60, EQUAL, 0, 0), (55, EQUAL, 0, -5), (64, RAST, 0, 3.5)])
def test_chop_keys_play_in_tune(tmp_path, formant, note, maqam, tonic, expected):
    """In keys mode C3 is the sound's own pitch; other keys transpose it, quarter tones included."""
    src = voiced(220.0, 1000.0, 1.0)
    inp, out = tmp_path / "src.f64", tmp_path / "chop.f64"
    src.astype("<f8").tofile(inp)
    cli("chop", inp, SR, 1, out, SR, KEYS_MODE, formant, GRID4, 0.5, 1.0, f"0:{note}:0.9", -1, 0, 0, 1, 0, maqam, tonic)
    y = np.fromfile(out, dtype="<f8").reshape(-1, 2)
    assert abs(cents(f0(y, 0.05, 0.2), 220.0 * 2 ** (expected / 12))) < 10


def test_chop_keeps_the_formant_when_asked(tmp_path):
    """Up a fifth: with formants kept the vowel's resonance stays near 1 kHz; classic moves it up."""
    src = voiced(220.0, 1000.0, 1.0)
    kept, _ = chop(tmp_path, src, KEYS_MODE, 1, GRID4, "0:67:0.9", 1.0)
    tape, _ = chop(tmp_path, src, KEYS_MODE, 0, GRID4, "0:67:0.9", 1.0)
    assert abs(peak_formant(kept) - 1000) < 150
    assert abs(peak_formant(tape) - 1000 * 2 ** (7 / 12)) < 200


def test_chop_reverse_and_stretch_per_slice(tmp_path):
    times = [0.0, 0.3, 0.55, 0.9, 1.2, 1.6]
    src = plucks(times)
    # slice 0 reversed: its loud attack comes at the end
    y, j = chop(tmp_path, src, PADS_MODE, 1, ONSETS, "0:36:0.5", 0.6, 0.5, (0, 1, 0, 1, 0))
    seg = np.abs(y[: j["slices"][1]].mean(axis=1))
    assert seg[len(seg) * 3 // 4:].max() > 3 * seg[: len(seg) // 4].max()
    # slice 1 stretched twice as long, same pitch
    plain, _ = chop(tmp_path, src, PADS_MODE, 1, ONSETS, "0:37:1", 1.2)
    long, _ = chop(tmp_path, src, PADS_MODE, 1, ONSETS, "0:37:1", 1.2, 0.5, (1, 0, 0, 2, 0))

    def length(x):
        e = np.abs(x.mean(axis=1))
        return np.nonzero(e > 1e-3)[0][-1] / SR
    assert length(long) == pytest.approx(2 * length(plain), rel=0.1)


def test_chop_demo_sound_is_ready(tmp_path):
    out = tmp_path / "demo.f64"
    cli("chopdemo", out, SR)
    y = np.fromfile(out, dtype="<f8").reshape(-1, 2)
    assert 4.5 < len(y) / SR < 5.5
    assert 0.1 < np.abs(y).max() < 1.0


# --- SouqSound Synth ---------------------------------------------------------------
INIT = 15  # plain saw, filter open, no macro


def synth(tmp: Path, preset, notes, held=1.0, total=1.6, **over):
    out = tmp / "synth.f64"
    kv = [f"{k}={v}" for k, v in over.items()]
    j = json.loads(cli("synth", out, SR, preset, ",".join(map(str, notes)), held, total, *kv))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


@pytest.mark.parametrize("shape", [0, 1, 2, 3, 1.5])
@pytest.mark.parametrize("maqam,tonic,note,offset", [(EQUAL, 0, 57, 0), (RAST, 0, 64, -50), (SABA, 2, 64, -50)])
def test_synth_plays_in_tune(tmp_path, shape, maqam, tonic, note, offset):
    y, _ = synth(tmp_path, INIT, [note], shape1=shape, maqam=maqam, tonic=tonic)
    assert abs(cents(f0(y), midi_hz(note + offset / 100))) < 5


def test_synth_sub_sits_an_octave_below(tmp_path):
    y, _ = synth(tmp_path, INIT, [57], sub=1.0, shape1=0)
    assert abs(cents(f0(y), midi_hz(45))) < 5


def test_synth_unison_spreads_in_stereo(tmp_path):
    def side(unison):
        y, _ = synth(tmp_path, INIT, [57], unison=unison, detune=0.5)
        return np.sqrt(((y[:, 0] - y[:, 1]) ** 2).mean()) / np.sqrt(((y[:, 0] + y[:, 1]) ** 2).mean())
    assert side(1) < 1e-6
    assert side(4) > 0.1


def test_synth_colour_macro_opens_the_filter(tmp_path):
    def highs(colour):
        y, _ = synth(tmp_path, INIT, [48], cutoff=0.5, colour=colour)
        s = np.abs(np.fft.rfft(y[SR // 4: SR, 0])) ** 2
        f = np.fft.rfftfreq(SR - SR // 4, 1 / SR)
        return s[f > 2000].sum() / s.sum()
    assert highs(1.0) > 3 * highs(0.0)


def test_synth_mono_glides_to_the_last_note(tmp_path):
    out = tmp_path / "seq.f64"
    cli("synthseq", out, SR, 4, 1.6, "0:50:1.4,0.4:57:1.0")  # Raï lead: mono, glide, Bayati on D
    y = np.fromfile(out, dtype="<f8").reshape(-1, 2)
    j = json.loads(cli("maqam", BAYATI, 2, 57))
    assert abs(cents(f0(y, 0.9, 1.35), j["hz"])) < 10  # vibrato from the motion macro stays within a few cents on average


@pytest.mark.parametrize("preset", range(16))
def test_synth_presets_are_clean_and_end(tmp_path, preset):
    y, j = synth(tmp_path, preset, [48, 55, 60, 63, 67], held=1.0, total=4.5)
    assert np.isfinite(y).all()
    assert 0.02 < np.abs(y).max() < 1.0
    assert np.abs(y[-SR // 4:]).max() < 2e-3
    assert j["active"] == 0


# --- SouqSound Pads ----------------------------------------------------------------
VOICE, STRINGS_T, GLASS, BREATH, NIGHT = 0, 1, 2, 3, 4
PADS_INIT = 11  # voice, mood in the middle, no motion, no spray, no reverb


def pads(tmp: Path, preset, notes, held=1.5, total=2.5, **over):
    out = tmp / "pads.f64"
    kv = [f"{k}={v}" for k, v in over.items()]
    j = json.loads(cli("pads", out, SR, preset, ",".join(map(str, notes)), held, total, *kv))
    return np.fromfile(out, dtype="<f8").reshape(-1, 2), j


@pytest.mark.parametrize("texture", [VOICE, STRINGS_T, GLASS, BREATH])
@pytest.mark.parametrize("maqam,tonic,note,offset", [(EQUAL, 0, 57, 0), (RAST, 0, 64, -50), (BAYATI, 2, 52, -50)])
def test_pads_play_in_tune(tmp_path, texture, maqam, tonic, note, offset):
    """Grains are resampled to the note: the texture sits on the key, quarter tones included.
    The breath is half noise, so its measured pitch wanders a little more."""
    y, _ = pads(tmp_path, PADS_INIT, [note], texture=texture, maqam=maqam, tonic=tonic)
    assert abs(cents(f0(y, 0.5, 1.4), midi_hz(note + offset / 100))) < (15 if texture == BREATH else 5)


def test_pads_night_has_its_sub_octave(tmp_path):
    y, _ = pads(tmp_path, PADS_INIT, [57], texture=NIGHT)
    assert abs(cents(f0(y, 0.5, 1.4), midi_hz(45))) < 5


@pytest.mark.parametrize("preset", range(12))
def test_pads_presets_are_clean_and_end(tmp_path, preset):
    y, j = pads(tmp_path, preset, [48, 55, 60, 63, 67], held=1.5, total=8.0, reverb=0)
    assert np.isfinite(y).all()
    assert 0.02 < np.abs(y).max() < 1.0
    assert np.abs(y[-SR // 4:]).max() < 1e-3
    assert j["active"] == 0


def test_pads_mood_brightens(tmp_path):
    def highs(mood):
        y, _ = pads(tmp_path, PADS_INIT, [57], texture=STRINGS_T, mood=mood)
        s = np.abs(np.fft.rfft(y[SR // 2: int(1.4 * SR), 0])) ** 2
        f = np.fft.rfftfreq(int(1.4 * SR) - SR // 2, 1 / SR)
        return s[f > 2000].sum() / s.sum()
    assert highs(0.9) > 3 * highs(0.1)


def test_pads_reverb_and_shimmer_tails(tmp_path):
    """The reverb rings after the release; shimmer brightens that tail with octaves above."""
    dry, _ = pads(tmp_path, PADS_INIT, [57], held=1.0, total=4.0, texture=GLASS, release=0, reverb=0)
    wet, _ = pads(tmp_path, PADS_INIT, [57], held=1.0, total=4.0, texture=GLASS, release=0, reverb=1)
    shim, _ = pads(tmp_path, PADS_INIT, [57], held=1.0, total=4.0, texture=GLASS, release=0, reverb=1, shimmer=1)

    def tail(x):
        return np.sqrt((x[int(1.5 * SR):int(2.5 * SR)] ** 2).mean())
    assert tail(wet) > 20 * max(tail(dry), 1e-6)

    def upper(x):
        seg = x[int(2.0 * SR):int(4.0 * SR)].mean(axis=1)
        s = np.abs(np.fft.rfft(seg)) ** 2
        f = np.fft.rfftfreq(len(seg), 1 / SR)
        return s[(f > 1500) & (f < 6000)].sum() / s.sum()
    assert upper(shim) > 5 * upper(wet)


def test_pads_shimmer_tail_always_dies(tmp_path):
    """Full shimmer and reverb on a big chord: loud but bounded, and silent in the end."""
    y, _ = pads(tmp_path, 5, [48, 55, 60, 64, 67, 72, 79], held=3.0, total=30.0, reverb=1, shimmer=1, mood=1, texture=NIGHT)
    assert np.isfinite(y).all()
    assert np.abs(y).max() < 1.0
    assert np.abs(y[-SR:]).max() < 1e-3
