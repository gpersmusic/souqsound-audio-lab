"""Upload -> validate -> queue -> worker -> report, with known test signals."""

import io
from urllib.parse import urlsplit

import numpy as np
import pytest
import soundfile as sf
from rq import SimpleWorker

from souqlab_server import db
from souqlab_server.jobs import queue


def wav_bytes(seconds=12.0, sr=48000, peak_dbfs=-23.0, fmt="WAV", subtype="PCM_24"):
    t = np.arange(int(seconds * sr)) / sr
    x = 10 ** (peak_dbfs / 20) * np.sin(2 * np.pi * 1000 * t)
    buf = io.BytesIO()
    sf.write(buf, np.stack([x, x], 1), sr, format=fmt, subtype=subtype)
    return buf.getvalue()


def path_of(url):
    u = urlsplit(url)
    return f"{u.path}?{u.query}"


def upload(client, project_id, data, name="mix.wav"):
    r = client.post(f"/v1/projects/{project_id}/uploads", json={"filename": name, "size_bytes": len(data)})
    assert r.status_code == 201, r.text
    body = r.json()
    put = client.put(path_of(body["upload"]["url"]), content=data)
    assert put.status_code == 200, put.text
    return body["audio_file_id"]


def run_worker():
    SimpleWorker([queue()], connection=queue().connection).work(burst=True)


def test_full_analysis_of_ebu_reference_sine(make_user, client_as):
    user = make_user()
    c = client_as(user)
    pid = c.post("/v1/projects", json={"name": "Test"}).json()["id"]
    fid = upload(c, pid, wav_bytes())
    done = c.post(f"/v1/audio-files/{fid}/complete")
    assert done.status_code == 200, done.text
    assert done.json()["format"] == "wav" and done.json()["bit_depth"] == 24
    job_id = done.json()["job"]["id"]
    assert c.get(f"/v1/jobs/{job_id}").json()["status"] == "queued"

    run_worker()

    job = c.get(f"/v1/jobs/{job_id}").json()
    assert job["status"] == "succeeded", job
    assert job["progress"] == 1.0
    rep = c.get(f"/v1/reports/{job['report_id']}").json()["report"]
    # EBU Tech 3341 case 1: stereo 1 kHz sine at -23 dBFS reads -23.0 LUFS
    assert rep["loudness"]["integrated_lufs"] == pytest.approx(-23.0, abs=0.1)
    assert rep["peaks"]["true_peak_dbtp"] == pytest.approx(-23.0, abs=0.1)
    assert rep["file"]["duration_seconds"] == pytest.approx(12.0)
    wf = c.get(f"/v1/audio-files/{fid}/waveform").json()
    assert wf["channels"] == 2
    stream = c.get(f"/v1/audio-files/{fid}/stream").json()["url"]
    audio = c.get(path_of(stream), headers={"Range": "bytes=0-99"})
    assert audio.status_code == 206 and len(audio.content) == 100


def test_other_user_cannot_touch_files(make_user, client_as):
    a, b = make_user(), make_user()
    ca = client_as(a)
    pid = ca.post("/v1/projects", json={"name": "A"}).json()["id"]
    fid = upload(ca, pid, wav_bytes(2))
    cb = client_as(b)
    assert cb.post(f"/v1/projects/{pid}/uploads", json={"filename": "x.wav", "size_bytes": 10}).status_code == 404
    assert cb.post(f"/v1/audio-files/{fid}/complete").status_code == 404
    assert cb.get(f"/v1/audio-files/{fid}/stream").status_code == 404


def test_fake_audio_is_rejected(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "P"}).json()["id"]
    fid = upload(c, pid, b"definitely not a wav file" * 100)
    r = c.post(f"/v1/audio-files/{fid}/complete")
    assert r.status_code == 422 and r.json()["error"]["code"] == "unreadable"
    row = db.one("select status from audiolab.audio_files where id=%s", (fid,))
    assert row["status"] == "rejected"


def test_wrong_extension_and_size_checks(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "P"}).json()["id"]
    r = c.post(f"/v1/projects/{pid}/uploads", json={"filename": "song.ogg", "size_bytes": 100})
    assert r.status_code == 415
    data = wav_bytes(1)
    r = c.post(f"/v1/projects/{pid}/uploads", json={"filename": "a.wav", "size_bytes": len(data) - 10})
    url = path_of(r.json()["upload"]["url"])
    assert c.put(url, content=data).status_code == 413  # bigger than declared


def test_upload_link_cannot_be_reused_or_forged(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "P"}).json()["id"]
    data = wav_bytes(1)
    r = c.post(f"/v1/projects/{pid}/uploads", json={"filename": "a.wav", "size_bytes": len(data)}).json()
    url = path_of(r["upload"]["url"])
    assert c.put(url, content=data).status_code == 200
    assert c.put(url, content=data).status_code == 409  # originals are write-once
    assert c.put(url.replace("sig=", "sig=0"), content=data).status_code == 403


def test_silent_file_reports_unmeasurable_loudness(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "P"}).json()["id"]
    buf = io.BytesIO()
    sf.write(buf, np.zeros((48000 * 3, 2)), 48000, format="WAV", subtype="PCM_16")
    fid = upload(c, pid, buf.getvalue())
    job_id = c.post(f"/v1/audio-files/{fid}/complete").json()["job"]["id"]
    run_worker()
    job = c.get(f"/v1/jobs/{job_id}").json()
    assert job["status"] == "succeeded"
    rep = c.get(f"/v1/reports/{job['report_id']}").json()["report"]
    assert rep["loudness"]["integrated_lufs"] is None
    assert rep["defects"]["silence"]["is_digital_silence"] is True
