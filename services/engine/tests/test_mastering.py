"""Mastering Studio through the API and worker: target reached, ceiling respected, re-measured."""

import numpy as np
import soundfile as sf

from souqlab_server import db

from test_end_to_end import path_of, run_worker
from test_mix_doctor import analysed_file, muddy_mix_bytes


def master(c, fid, **body):
    r = c.post(f"/v1/audio-files/{fid}/master", json=body)
    assert r.status_code == 202, r.text
    run_worker()
    return c.get(f"/v1/jobs/{r.json()['id']}").json()


def test_master_reaches_target_and_is_measured_again(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(10))
    profiles = c.get("/v1/mastering/profiles").json()
    pop = next(p for p in profiles["builtin"] if p["slug"] == "pop")
    job = master(c, fid, profile="pop", target_lufs=pop["target_lufs"], ceiling_dbtp=pop["ceiling_dbtp"],
                 limiter_release_ms=pop["limiter_release_ms"], chain=pop["chain"])
    assert job["status"] == "succeeded", job
    res = job["result"]
    m = res["master"]
    assert m["passed"] and abs(m["achieved_lufs"] - pop["target_lufs"]) <= 0.1
    assert m["true_peak_dbtp"] <= pop["ceiling_dbtp"]
    v = res["validation"]
    assert v["stored_bit_exact"] and v["analysis_agrees_lufs"] and v["analysis_true_peak_under_ceiling"]
    assert res["comparison"] is not None
    f = db.one("select * from audiolab.audio_files where id=%s", (res["master_file_id"],))
    assert f["role"] == "master" and str(f["parent_file_id"]) == fid and "Master Pop -11 LUFS" in f["original_filename"]
    chain = db.one("select chain from audiolab.processing_chains where id=%s", (f["chain_id"],))["chain"]
    assert chain[-1]["type"] == "limiter" and chain[-1]["params"]["ceiling_dbtp"] == pop["ceiling_dbtp"]
    # the downloadable file is the measured master
    dl = c.get(f"/v1/audio-files/{f['id']}/download").json()
    assert dl["filename"].startswith("souqsoundlab - ")
    import io
    y, sr = sf.read(io.BytesIO(c.get(path_of(dl["url"])).content), dtype="float64")
    from souqlab_dsp.loudness import measure_loudness
    assert abs(measure_loudness(y, sr).integrated_lufs - m["achieved_lufs"]) < 0.02
    # a master exports to 24-bit without clipping
    r = c.post(f"/v1/audio-files/{f['id']}/exports", json={"format": "wav24"})
    run_worker()
    assert c.get(f"/v1/jobs/{r.json()['id']}").json()["status"] == "succeeded"


def test_custom_settings_and_profiles(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(6))
    job = master(c, fid, profile_name="My / club", target_lufs=-9, ceiling_dbtp=-0.5, chain=[])
    assert job["status"] == "succeeded", job
    m = job["result"]["master"]
    assert abs(m["achieved_lufs"] + 9) <= 0.1 and m["true_peak_dbtp"] <= -0.5
    assert any("Streaming services" in w for w in m["warnings"])
    name = db.one("select original_filename from audiolab.audio_files where id=%s",
                  (job["result"]["master_file_id"],))["original_filename"]
    assert "/" not in name
    # saved profiles are private and validated
    p = c.post("/v1/mastering/profiles", json={"name": "Mine", "based_on": "trap", "target_lufs": -10,
                                               "ceiling_dbtp": -1, "chain": []})
    assert p.status_code == 201, p.text
    assert [x["name"] for x in c.get("/v1/mastering/profiles").json()["mine"]] == ["Mine"]
    other = client_as(make_user())
    assert other.get("/v1/mastering/profiles").json()["mine"] == []
    assert other.delete(f"/v1/mastering/profiles/{p.json()['id']}").status_code == 404


def test_invalid_master_requests(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    bad = [dict(target_lufs=-2, ceiling_dbtp=-1), dict(target_lufs=-14, ceiling_dbtp=1),
           dict(target_lufs=-14, ceiling_dbtp=-1, chain=[{"type": "limiter", "params": {}}]),
           dict(target_lufs=-14, ceiling_dbtp=-1, chain=[{"type": "nope"}])]
    for b in bad:
        r = c.post(f"/v1/audio-files/{fid}/master", json=b)
        assert r.status_code == 422, (b, r.text)
    other = client_as(make_user())
    assert other.post(f"/v1/audio-files/{fid}/master", json=dict(target_lufs=-14, ceiling_dbtp=-1)).status_code == 404
    assert db.one("select count(*) as n from audiolab.processing_jobs where kind='master' and audio_file_id=%s", (fid,))["n"] == 0
