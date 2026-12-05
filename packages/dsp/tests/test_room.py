"""Room calibration on simulated rooms whose resonances and decay times are known."""

from __future__ import annotations

import math

import numpy as np
import pytest
from scipy import signal

from souqlab_dsp import room
from souqlab_dsp.process.filters import peaking_sos

FS = room.FS


def room_ir(modes, rt60=0.3, tail_db=-55.0, seed=1, seconds=1.5):
    """A direct sound shaped by known peaking filters (the room modes), plus a diffuse decaying tail.

    At -55 dB per sample a 0.3 s tail carries about 25 dB less energy than the direct sound.
    """
    n = int(seconds * FS)
    h = np.zeros(n)
    h[0] = 1.0
    for f0, gain, q in modes:
        h = signal.sosfilt(peaking_sos(f0, gain, q, FS), h)
    rng = np.random.default_rng(seed)
    t = np.arange(n) / FS
    tail = rng.standard_normal(n) * np.exp(-6.9078 * t / rt60) * 10 ** (tail_db / 20)
    tail[: int(0.003 * FS)] = 0
    return h + tail


def record(ir_l, ir_r, latency=1234, noise_db=-90.0, fs_out=FS, seed=2):
    s = room.sweep_signal()
    y = signal.fftconvolve(s[:, 0], ir_l)
    if ir_r is not None:
        y += signal.fftconvolve(s[:, 1], ir_r)
    y = np.concatenate([np.zeros(latency), y])
    y += np.random.default_rng(seed).standard_normal(len(y)) * 10 ** (noise_db / 20)
    if fs_out != FS:
        g = math.gcd(FS, fs_out)
        y = signal.resample_poly(y, fs_out // g, FS // g)
    return y[:, None]


LEFT = [(52.0, 8.0, 6.0), (117.0, 6.0, 8.0), (85.0, -12.0, 5.0)]
RIGHT = [(70.0, 7.0, 6.0)]


def near(items, f0, tol=0.04):
    return [d for d in items if abs(d["freq_hz"] / f0 - 1) <= tol]


def test_sweep_file_layout():
    s = room.sweep_signal()
    assert s.shape == (int((room.LEAD_SECONDS + 2 * room.SWEEP_SECONDS + room.GAP_SECONDS + room.TAIL_SECONDS)
                           * FS), 2)
    assert abs(np.max(np.abs(s)) - room.SWEEP_PEAK) < 1e-3
    lead = int(room.LEAD_SECONDS * FS)
    assert np.all(s[:lead] == 0)
    l_on = np.nonzero(s[:, 0])[0]
    r_on = np.nonzero(s[:, 1])[0]
    assert l_on[-1] < r_on[0]  # left first, then right, never together
    assert abs((r_on[0] - l_on[0]) / FS - room.R_OFFSET_SECONDS) < 1e-3


def test_finds_known_resonances_per_speaker_and_corrects_them():
    rep = room.analyse(record(room_ir(LEFT), room_ir(RIGHT, seed=3), fs_out=44_100), 44_100)
    assert rep["mode"] == "sweep" and set(rep["channels"]) == {"L", "R"}
    left, right = rep["channels"]["L"], rep["channels"]["R"]
    assert left["snr_db"] > 60 and right["snr_db"] > 60

    # left: the two modes and the dip, at the right frequency and level
    for f0, gain, _ in LEFT[:2]:
        hit = near(left["resonances"], f0)
        assert hit, (f0, left["resonances"])
        assert abs(hit[0]["level_db"] - gain) <= 1.5
    assert near(left["dips"], 85.0)
    assert not near(left["resonances"], 70.0)
    # right: its own mode only
    assert near(right["resonances"], 70.0) and not near(right["resonances"], 52.0)

    # the correction only cuts, sits on the modes, and flattens them
    for ch in (left, right):
        assert ch["filters"] and all(f["gain_db"] < 0 for f in ch["filters"])
        assert ch["stats"]["max_peak_after_db"] <= 1.5
        assert ch["stats"]["spread_after_db"] < ch["stats"]["spread_db"]
    cut52 = near(left["filters"], 52.0)
    assert cut52 and abs(cut52[0]["gain_db"] + 8.0) <= 1.5
    # the dip is not filled: no filter near it
    assert not near(left["filters"], 85.0, tol=0.08)
    assert rep["warnings"] == []


def test_flat_room_needs_no_correction():
    rep = room.analyse(record(room_ir([]), room_ir([], seed=4)), FS)
    for ch in rep["channels"].values():
        assert ch["filters"] == []
        assert ch["stats"]["max_peak_db"] < 2.0


@pytest.mark.parametrize("rt60", [0.25, 0.6])
def test_decay_time_matches_the_simulated_room(rt60):
    rep = room.analyse(record(room_ir([], rt60=rt60, tail_db=-6), room_ir([], rt60=rt60, tail_db=-6, seed=5)), FS)
    t = rep["channels"]["L"]["decay_s"]
    # a low octave holds few cycles of a random tail, so one measurement scatters more there
    for band, tol in (("250", 0.2), ("500", 0.1), ("1000", 0.1), ("2000", 0.1), ("4000", 0.1)):
        assert t[band] is not None and abs(t[band] / rt60 - 1) < tol, (band, t[band])


def test_one_speaker_and_late_recording():
    y = record(room_ir(LEFT), None, latency=0)[int(0.5 * FS):]  # recording started half a second late
    rep = room.analyse(y, FS)
    assert list(rep["channels"]) == ["M"] and "one_speaker" in rep["warnings"]
    assert near(rep["channels"]["M"]["resonances"], 52.0)


def test_impulse_response_file():
    ir = room_ir(LEFT)[: int(1.0 * FS)]
    rep = room.analyse(np.stack([ir, ir], axis=1) * 0.5, FS)
    assert rep["mode"] == "impulse" and list(rep["channels"]) == ["M"]
    assert near(rep["channels"]["M"]["resonances"], 117.0)


def test_rejects_recordings_without_the_sweep():
    noise = np.random.default_rng(7).standard_normal((int(25 * FS), 1)) * 0.1
    with pytest.raises(room.RoomError) as e:
        room.analyse(noise, FS)
    assert e.value.code == "no_sweep"
    with pytest.raises(room.RoomError) as e:
        room.analyse(np.zeros((FS * 10, 1)), FS)
    assert e.value.code == "silent"


def test_clipping_is_reported():
    y = record(room_ir(LEFT), room_ir(RIGHT, seed=3)) * 20
    rep = room.analyse(np.clip(y, -1, 1), FS)
    assert "clipping" in rep["warnings"]


def test_equalizer_apo_text():
    txt = room.equalizer_apo({"L": [{"type": "peaking", "freq_hz": 52.3, "gain_db": -7.96, "q": 5.5}],
                              "R": [{"type": "peaking", "freq_hz": 70.0, "gain_db": -6.0, "q": 4.0}]})
    assert "Preamp: 0 dB" in txt
    assert "Channel: L\nFilter 1: ON PK Fc 52.3 Hz Gain -8.0 dB Q 5.50" in txt
    assert "Channel: R\nFilter 1: ON PK Fc 70 Hz Gain -6.0 dB Q 4.00" in txt
    assert txt.rstrip().endswith("Channel: all")
