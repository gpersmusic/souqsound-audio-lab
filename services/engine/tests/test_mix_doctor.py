"""Mix Doctor -> chain -> preview -> render, end to end through the API and worker."""

import io

import numpy as np
import pytest
import soundfile as sf
from scipy import signal

from souqlab_server import db

from test_end_to_end import path_of, run_worker, upload

SR = 44100


def muddy_mix_bytes(seconds=12):
    """Pink-ish noise with a +7 dB bump at 250 Hz: a mix with measurable mud."""
    rng = np.random.default_rng(5)
    n = seconds * SR
    spec = np.fft.rfft(rng.standard_normal((n, 2)), axis=0)
    f = np.fft.rfftfreq(n, 1 / SR)
    f[0] = f[1]
    x = np.fft.irfft(spec / np.sqrt(f)[:, None], n, axis=0)
    x = signal.sosfiltfilt(signal.butter(4, 25, "highpass", fs=SR, output="sos"), x, axis=0)
    x = 0.5 * x.mean(axis=1, keepdims=True) + 0.1 * x  # mostly centred
    x *= 10 ** (-20 / 20) / np.sqrt(np.mean(x**2))
    A = 10 ** (7 / 40)
    w0 = 2 * np.pi * 250 / SR
    alpha = np.sin(w0) / (2 * 1.2)
    b = [1 + alpha * A, -2 * np.cos(w0), 1 - alpha * A]
    a = [1 + alpha / A, -2 * np.cos(w0), 1 - alpha / A]
    x = signal.lfilter(b, a, x, axis=0)
    buf = io.BytesIO()
    sf.write(buf, x, SR, format="WAV", subtype="PCM_24")
    return buf.getvalue()


def analysed_file(c, data, name="mix.wav"):
    pid = c.post("/v1/projects", json={"name": "Doctor"}).json()["id"]
    fid = upload(c, pid, data, name)
    job_id = c.post(f"/v1/audio-files/{fid}/complete").json()["job"]["id"]
    run_worker()
    job = c.get(f"/v1/jobs/{job_id}").json()
    assert job["status"] == "succeeded", job
    return pid, fid, job


def test_diagnose_suggest_preview_render(make_user, client_as):
    user = make_user()
    c = client_as(user)
    _, fid, job = analysed_file(c, muddy_mix_bytes())
    rep = c.get(f"/v1/reports/{job['report_id']}").json()
    issues = {r["issue_type"]: r for r in rep["diagnosis"]["recommendations"]}
    assert "mud" in issues, list(issues)
    rows = db.all_rows("select * from audiolab.mix_recommendations where report_id=%s", (job["report_id"],))
    mud = next(r for r in rows if r["issue_type"] == "mud")
    assert mud["suggested_correction"]["type"] == "peaking_eq" and mud["measured_value"] >= 3

    sug = c.post(f"/v1/audio-files/{fid}/suggested-chain", json={"recommendation_ids": [str(mud["id"])]})
    assert sug.status_code == 200, sug.text
    chain = sug.json()["chain"]
    assert [m["type"] for m in chain] == ["peaking_eq"] and chain[0]["source"] == str(mud["id"])

    saved = c.post("/v1/chains", json={"source_file_id": fid, "name": "Less mud", "chain": chain})
    assert saved.status_code == 201, saved.text
    chain_id = saved.json()["id"]

    pv = c.post(f"/v1/chains/{chain_id}/preview", json={"start_seconds": 4, "duration_seconds": 5})
    assert pv.status_code == 202, pv.text
    run_worker()
    pj = c.get(f"/v1/jobs/{pv.json()['id']}").json()
    assert pj["status"] == "succeeded", pj
    res = pj["result"]
    assert res["duration_seconds"] == pytest.approx(5.0) and res["start_seconds"] == pytest.approx(4.0)
    assert res["processed"]["integrated_lufs"] < res["original"]["integrated_lufs"]  # a cut lowers loudness
    for k in ("original_url", "processed_url"):
        audio = c.get(path_of(res[k]))
        assert audio.status_code == 200
        x, sr = sf.read(io.BytesIO(audio.content))
        assert sr == SR and x.shape == (5 * SR, 2)

    rj = c.post(f"/v1/chains/{chain_id}/render")
    assert rj.status_code == 202
    run_worker()
    job = c.get(f"/v1/jobs/{rj.json()['id']}").json()
    assert job["status"] == "succeeded", job
    out = job["result"]
    assert all(out["validation"][k] for k in ("same_length", "same_channels", "same_sample_rate", "stored_bit_exact",
                                               "report_valid"))
    mud_cmp = next(i for i in out["comparison"]["issues"] if i["issue_type"] == "mud")
    assert mud_cmp["after"] is None or mud_cmp["after"] < mud_cmp["before"] * 0.5
    f = db.one("select * from audiolab.audio_files where id=%s", (out["render_file_id"],))
    assert f["role"] == "render" and str(f["parent_file_id"]) == fid and str(f["chain_id"]) == chain_id
    assert f["status"] == "ready" and f["bit_depth"] == 32
    # the original is untouched and still has its own report
    orig = db.one("select status, storage_key from audiolab.audio_files where id=%s", (fid,))
    assert orig["status"] == "ready" and "/originals/" in orig["storage_key"]
    rr = c.get(f"/v1/reports/{out['report_id']}").json()
    assert rr["audio_file_id"] == out["render_file_id"]
    # the render can be downloaded as an attachment, exactly as stored
    dl = c.get(f"/v1/audio-files/{out['render_file_id']}/download").json()
    assert dl["filename"].endswith(".wav") and dl["bit_depth"] == 32
    assert dl["filename"].startswith("souqsoundlab - ") and "dl=souqsoundlab" in dl["url"]
    got = c.get(path_of(dl["url"]))
    assert got.status_code == 200 and "attachment" in got.headers["content-disposition"]
    y, sr = sf.read(io.BytesIO(got.content))
    assert sr == SR and y.shape == (12 * SR, 2)


def test_invalid_chains_are_rejected(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    bad = [
        [{"type": "reverb"}],
        [{"type": "peaking_eq", "params": {"freq_hz": 1000, "gain_db": 99, "q": 1}}],
        [{"type": "gain", "params": {"gain_db": 1, "extra": 2}}],
    ]
    for ch in bad:
        r = c.post("/v1/chains", json={"source_file_id": fid, "chain": ch})
        assert r.status_code == 422 and r.json()["error"]["code"] == "invalid_chain"


def test_chains_and_recommendations_are_private(make_user, client_as):
    # client_as switches the signed-in user for every client, so act in turn
    a, b = make_user(), make_user()
    ca = client_as(a)
    _, fid, job = analysed_file(ca, muddy_mix_bytes(3))
    ch = ca.post("/v1/chains", json={"source_file_id": fid, "chain": [{"type": "gain"}]}).json()
    rec = db.one("select id from audiolab.mix_recommendations where report_id=%s limit 1", (job["report_id"],))
    assert rec is not None
    cb = client_as(b)
    assert cb.get(f"/v1/chains/{ch['id']}").status_code == 404
    assert cb.post(f"/v1/chains/{ch['id']}/render").status_code == 404
    assert cb.post(f"/v1/chains/{ch['id']}/preview", json={}).status_code == 404
    assert cb.post("/v1/chains", json={"source_file_id": fid, "chain": []}).status_code == 404
    assert cb.patch(f"/v1/recommendations/{rec['id']}", json={"status": "dismissed"}).status_code == 404
    assert cb.post(f"/v1/audio-files/{fid}/suggested-chain", json={}).status_code == 404
    ca = client_as(a)
    assert ca.patch(f"/v1/recommendations/{rec['id']}", json={"status": "dismissed"}).json()["status"] == "dismissed"


def test_render_reports_peaks_above_full_scale(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    ch = c.post("/v1/chains", json={"source_file_id": fid, "chain": [{"type": "gain", "params": {"gain_db": 24}}]}).json()
    rid = c.post(f"/v1/chains/{ch['id']}/render").json()["id"]
    run_worker()
    out = c.get(f"/v1/jobs/{rid}").json()["result"]
    assert out["validation"]["above_full_scale"] is True and out["warnings"]


def test_masking_between_two_files(make_user, client_as):
    c = client_as(make_user())
    pid, fa, _ = analysed_file(c, muddy_mix_bytes(4))
    fb = upload(c, pid, muddy_mix_bytes(4), "other.wav")
    c.post(f"/v1/audio-files/{fb}/complete")
    run_worker()
    r = c.post("/v1/masking", json={"file_a": fa, "file_b": fb})
    assert r.status_code == 200, r.text
    assert any(x["freq_low_hz"] <= 250 <= x["freq_high_hz"] for x in r.json()["regions"])


@pytest.mark.parametrize("fmt,ext,bits", [("wav24", "wav", 24), ("wav16", "wav", 16), ("mp3_320", "mp3", None)])
def test_export_formats_are_verified_and_downloadable(make_user, client_as, fmt, ext, bits):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(4))
    r = c.post(f"/v1/audio-files/{fid}/exports", json={"format": fmt})
    assert r.status_code == 202, r.text
    run_worker()
    job = c.get(f"/v1/jobs/{r.json()['id']}").json()
    assert job["status"] == "succeeded", job
    v = job["result"]["validation"]
    assert v["passed"] and v["bit_depth"] == bits
    eid = job["result"]["export_file_id"]
    row = db.one("select * from audiolab.export_history where render_file_id=%s", (eid,))
    assert row["validated"] is True and row["format"] == ext
    dl = c.get(f"/v1/audio-files/{eid}/download").json()
    assert dl["filename"].endswith(f".{ext}")
    assert dl["filename"].startswith("souqsoundlab - ") and dl["filename"].count("souqsoundlab") == 1
    got = c.get(path_of(dl["url"]))
    assert got.status_code == 200 and len(got.content) == dl["size_bytes"]


def test_export_refuses_clipping(make_user, client_as):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    ch = c.post("/v1/chains", json={"source_file_id": fid, "chain": [{"type": "gain", "params": {"gain_db": 24}}]}).json()
    c.post(f"/v1/chains/{ch['id']}/render")
    run_worker()
    render_id = db.one("select id from audiolab.audio_files where parent_file_id=%s and role='render'", (fid,))["id"]
    r = c.post(f"/v1/audio-files/{render_id}/exports", json={"format": "wav24"})
    run_worker()
    job = c.get(f"/v1/jobs/{r.json()['id']}").json()
    assert job["status"] == "failed" and job["error_code"] == "over_full_scale"
    assert c.post(f"/v1/audio-files/{render_id}/exports", json={"format": "ogg"}).status_code == 422
