"""Room Calibration: download the sweep, upload a recording of it, get a room profile and its correction."""

import io

import numpy as np
import soundfile as sf
from scipy import signal

from souqlab_dsp import room
from souqlab_dsp.process.filters import peaking_sos
from souqlab_server import db

from test_end_to_end import path_of, run_worker


def recording_bytes(sweep: np.ndarray, sr: int) -> bytes:
    """What a microphone hears in a room with a +8 dB mode at 50 Hz (left) and +6 dB at 90 Hz (right)."""
    def ir(f0, gain):
        h = np.zeros(sr)
        h[0] = 1.0
        return signal.sosfilt(peaking_sos(f0, gain, 6.0, sr), h)
    y = signal.fftconvolve(sweep[:, 0], ir(50.0, 8.0)) + signal.fftconvolve(sweep[:, 1], ir(90.0, 6.0))
    y = np.concatenate([np.zeros(sr // 3), y]) * 0.5
    y += np.random.default_rng(0).standard_normal(len(y)) * 1e-4
    buf = io.BytesIO()
    sf.write(buf, y, sr, format="WAV", subtype="PCM_24")
    return buf.getvalue()


def upload_measurement(c, data: bytes, name: str) -> dict:
    r = c.post("/v1/room/uploads", json={"filename": name, "size_bytes": len(data)})
    assert r.status_code == 201, r.text
    body = r.json()
    assert c.put(path_of(body["upload"]["url"]), content=data).status_code == 200
    done = c.post(f"/v1/audio-files/{body['audio_file_id']}/complete")
    assert done.status_code == 200, done.text
    return done.json()


def test_measure_a_room_end_to_end(make_user, client_as):
    owner = make_user()
    c = client_as(owner)
    r = c.get("/v1/room/sweep.wav")
    assert r.status_code == 200 and "souqsoundlab - " in r.headers["content-disposition"]
    sweep, sr = sf.read(io.BytesIO(r.content), dtype="float64")
    assert sr == 48_000 and sweep.shape[1] == 2
    assert np.max(np.abs(sweep - room.sweep_signal())) < 1e-6  # 24-bit file holds the exact sweep

    done = upload_measurement(c, recording_bytes(sweep, sr), "Mesure studio.wav")
    assert done["job"]["kind"] == "room_analysis"
    listed = c.get("/v1/room/profiles").json()
    assert listed["jobs"] and listed["jobs"][0]["name"] == "Mesure studio"
    run_worker()
    job = c.get(f"/v1/jobs/{done['job']['id']}").json()
    assert job["status"] == "succeeded", job
    pid = job["result"]["room_profile_id"]

    listed = c.get("/v1/room/profiles").json()
    assert listed["jobs"] == [] and [p["id"] for p in listed["profiles"]] == [pid]
    prof = c.get(f"/v1/room/profiles/{pid}").json()
    assert prof["name"] == "Mesure studio" and prof["channels"] == ["L", "R"]
    left = prof["response"]["channels"]["L"]
    right = prof["response"]["channels"]["R"]
    assert any(abs(x["freq_hz"] - 50) < 2 and abs(x["level_db"] - 8) < 1.5 for x in left["resonances"])
    assert any(abs(x["freq_hz"] - 90) < 3 for x in right["resonances"])
    assert prof["correction"]["monitoring_only"] is True
    cuts = prof["correction"]["channels"]["L"]
    assert cuts and all(f["gain_db"] < 0 for f in cuts)

    apo = c.get(f"/v1/room/profiles/{pid}/equalizer-apo.txt")
    assert apo.status_code == 200 and "Channel: L" in apo.text and "ON PK Fc" in apo.text

    # the measurement sits in a hidden project, not among the user's songs
    f = db.one("select a.role, a.storage_key, p.status from audiolab.audio_files a "
               "join audiolab.projects p on p.id = a.project_id where a.id = %s", (prof["measurement_file_id"],))
    assert f["role"] == "room_measurement" and "/room/" in f["storage_key"] and f["status"] == "archived"

    assert c.patch(f"/v1/room/profiles/{pid}", json={"name": "Cabine B"}).json()["name"] == "Cabine B"
    other = client_as(make_user())
    assert other.get(f"/v1/room/profiles/{pid}").status_code == 404
    assert other.delete(f"/v1/room/profiles/{pid}").status_code == 404
    c = client_as(owner)  # the test client's user is global: switch back
    d = c.delete(f"/v1/room/profiles/{pid}")
    assert d.status_code == 204, d.text
    assert c.get("/v1/room/profiles").json()["profiles"] == []


def test_a_song_is_not_a_measurement(make_user, client_as):
    c = client_as(make_user())
    sr = 48_000
    t = np.arange(20 * sr) / sr
    buf = io.BytesIO()
    sf.write(buf, 0.3 * np.sin(2 * np.pi * 220 * t), sr, format="WAV", subtype="PCM_16")
    done = upload_measurement(c, buf.getvalue(), "song.wav")
    run_worker()
    job = c.get(f"/v1/jobs/{done['job']['id']}").json()
    assert job["status"] == "failed" and job["error_code"] == "no_sweep"
    listed = c.get("/v1/room/profiles").json()
    assert listed["profiles"] == [] and listed["jobs"][0]["status"] == "failed"
