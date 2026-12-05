"""Reference Studio: upload a reference, compare a mix with it."""

import io

import numpy as np
import soundfile as sf

from souqlab_server import db

from test_end_to_end import path_of, run_worker
from test_mix_doctor import SR, muddy_mix_bytes


def upload_as(c, pid, data, name, role):
    r = c.post(f"/v1/projects/{pid}/uploads", json={"filename": name, "size_bytes": len(data), "role": role})
    assert r.status_code == 201, r.text
    body = r.json()
    assert c.put(path_of(body["upload"]["url"]), content=data).status_code == 200
    assert c.post(f"/v1/audio-files/{body['audio_file_id']}/complete").status_code == 200
    return body["audio_file_id"]


def louder(data: bytes, db_gain: float) -> bytes:
    x, sr = sf.read(io.BytesIO(data), dtype="float64")
    buf = io.BytesIO()
    sf.write(buf, x * 10 ** (db_gain / 20), sr, format="WAV", subtype="FLOAT")
    return buf.getvalue()


def test_compare_with_a_reference(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "Ref"}).json()["id"]
    mix = muddy_mix_bytes(8)
    fm = upload_as(c, pid, mix, "mix.wav", "original")
    fr = upload_as(c, pid, louder(mix, 6), "Hit Song.wav", "reference")
    run_worker()
    f = db.one("select role, storage_key from audiolab.audio_files where id=%s", (fr,))
    assert f["role"] == "reference" and "/references/" in f["storage_key"]
    assert db.one("select title from audiolab.reference_tracks where audio_file_id=%s", (fr,))["title"] == "Hit Song"
    r = c.post("/v1/reference/compare", json={"mix_file_id": fm, "reference_file_id": fr})
    assert r.status_code == 200, r.text
    out = r.json()
    assert abs(out["loudness_gap_lu"] - 6) < 0.05
    assert all(abs(x["difference_db"]) < 0.05 for x in out["regions"] if x["measured"])
    assert out["reference_name"] == "Hit Song.wav" and out["suggested_chain"] == []


def test_reference_privacy_and_validation(make_user, client_as):
    c = client_as(make_user())
    pid = c.post("/v1/projects", json={"name": "Ref"}).json()["id"]
    fm = upload_as(c, pid, muddy_mix_bytes(4), "mix.wav", "original")
    run_worker()
    bad = c.post(f"/v1/projects/{pid}/uploads", json={"filename": "x.wav", "size_bytes": 10, "role": "render"})
    assert bad.status_code == 422
    other = client_as(make_user())
    assert other.post("/v1/reference/compare", json={"mix_file_id": fm, "reference_file_id": fm}).status_code == 404
