"""DSP worker: analysis, Mix Doctor, chain previews and renders.

A job reaches `succeeded` only after its output was validated: reports pass
`validate_report`, rendered files are re-read from storage and compared with
what was computed, and renders are measured again before anything is shown.
Any exception marks the job `failed` with a reason the user can read; nothing
partial is shown as done.
"""

from __future__ import annotations

import io
import json
import re
import logging
import traceback
import uuid
from datetime import datetime, timezone

import numpy as np
import soundfile as sf

from souqlab_dsp import (
    DSP_VERSION,
    AnalysisSettings,
    AudioBuffer,
    DiagnosisSettings,
    UnsupportedAudioError,
    analyze,
    decode,
    diagnose,
)
from souqlab_dsp.master import MasterError, master, normalize_settings
from souqlab_dsp.room import RoomError, analyse as analyse_room
from souqlab_dsp.export import FORMATS, ExportError, verify_export, write_export
from souqlab_dsp.loudness import measure_loudness, subblock_bounds
from souqlab_dsp.process import ChainError, chain_hash, normalize_chain, render_chain
from souqlab_dsp.truepeak import measure_true_peak

from . import db
from .config import get_settings
from .naming import download_name
from .storage import make_storage, sha256_of

log = logging.getLogger("souqlab.worker")

PREVIEW_MAX_SECONDS = 30.0
PRE_ROLL_SECONDS = 3.0  # lets compressors and limiters settle before the heard part
POST_ROLL_SECONDS = 1.0  # zero-phase filters look ahead


class JobError(Exception):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _now() -> datetime:
    return datetime.now(timezone.utc)


def _update(job_id, **fields) -> None:
    sets = ", ".join(f"{k} = %({k})s" for k in fields)
    db.execute(f"update audiolab.processing_jobs set {sets} where id = %(id)s", {**fields, "id": job_id})


def _start(job_id: str, kind: str) -> tuple[dict, dict] | None:
    job = db.one("select * from audiolab.processing_jobs where id = %s", (job_id,))
    if job is None:
        log.warning("job %s not found", job_id)
        return None
    if job["status"] not in ("queued", "running") or job["kind"] != kind:
        return None
    f = db.one("select * from audiolab.audio_files where id = %s and owner_id = %s",
               (job["audio_file_id"], job["owner_id"]))
    return job, f


def _decode_checked(storage, settings, f: dict) -> AudioBuffer:
    if f is None or f["status"] != "ready":
        raise UnsupportedAudioError("not_ready", "The audio file is not ready.")
    with storage.local_copy(f["storage_key"]) as path:
        buf = decode(path, max_duration_seconds=settings.max_duration_seconds)
    if buf.sample_rate != f["sample_rate"] or buf.channels != f["channels"]:
        raise UnsupportedAudioError("decode_mismatch", "Decoded audio does not match the uploaded file.")
    return buf


def _run(job_id: str, kind: str, body) -> str:
    started = _start(job_id, kind)
    if started is None:
        return "skipped"
    job, f = started
    _update(job_id, status="running", stage="decoding", progress=0.05, started_at=_now(), dsp_version=DSP_VERSION)
    try:
        result = body(job, f)
        _update(job_id, status="succeeded", stage="done", progress=1.0, finished_at=_now(),
                result=db.Jsonb(result) if result is not None else None)
        return "succeeded"
    except (UnsupportedAudioError, JobError) as e:
        _update(job_id, status="failed", stage="failed", error_code=e.code, error_message=e.message,
                finished_at=_now())
        return "failed"
    except ExportError as e:
        _update(job_id, status="failed", stage="failed", error_code=e.code, error_message=e.message,
                finished_at=_now())
        return "failed"
    except ChainError as e:
        _update(job_id, status="failed", stage="failed", error_code="invalid_chain", error_message=str(e),
                finished_at=_now())
        return "failed"
    except Exception as e:  # noqa: BLE001
        log.error("%s job %s failed: %s\n%s", kind, job_id, e, traceback.format_exc())
        _update(job_id, status="failed", stage="failed", error_code=f"{kind}_error",
                error_message=f"The {kind} failed. The error was logged; no result was saved.", finished_at=_now())
        return "failed"


# ----------------------------------------------------------------- analysis
def _analyze_and_store(storage, job: dict, f: dict, buf: AudioBuffer, progress=None) -> dict:
    """Analysis + Mix Doctor for one decoded file; stores report, waveform and
    recommendations. Returns the stored report row (id, report, diagnosis)."""
    s = AnalysisSettings()
    report = analyze(buf, s, progress=progress)
    waveform = report.pop("_waveform")
    if not report["validation"]["passed"]:
        raise RuntimeError("Report failed validation: " + "; ".join(report["validation"]["errors"]))
    diagnosis = diagnose(report, buf.samples, buf.sample_rate, DiagnosisSettings())
    wf_key = f["storage_key"].replace("/originals/", "/derived/").replace("/renders/", "/derived/")
    wf_key = wf_key.rsplit(".", 1)[0] + f".{s.hash()}.waveform.json"
    storage.put_bytes(wf_key, json.dumps(waveform, separators=(",", ":")).encode())
    pk, ld, lv, st = report["peaks"], report["loudness"], report["levels"], report["stereo"]
    with db.pool().connection() as conn, conn.transaction():
        row = conn.execute(
            """insert into audiolab.analysis_reports
               (owner_id, audio_file_id, job_id, schema_version, dsp_version, settings_hash, integrated_lufs,
                loudness_range_lu, true_peak_dbtp, sample_peak_dbfs, rms_dbfs, crest_factor_db, plr_db,
                correlation, finding_count, report, waveform_key, diagnosis)
               values (%(owner)s, %(file)s, %(job)s, %(sv)s, %(dv)s, %(sh)s, %(il)s, %(lra)s, %(tp)s, %(sp)s,
                       %(rms)s, %(cf)s, %(plr)s, %(corr)s, %(fc)s, %(rep)s, %(wf)s, %(dx)s)
               on conflict (audio_file_id, dsp_version, settings_hash) do update set
                 job_id = excluded.job_id, report = excluded.report, waveform_key = excluded.waveform_key,
                 diagnosis = excluded.diagnosis, created_at = now()
               returning id""",
            {
                "owner": job["owner_id"], "file": f["id"], "job": job["id"], "sv": report["schema_version"],
                "dv": report["dsp_version"], "sh": report["settings_hash"], "il": ld["integrated_lufs"],
                "lra": ld["loudness_range_lu"], "tp": pk["true_peak_dbtp"], "sp": pk["sample_peak_dbfs"],
                "rms": lv["rms_dbfs"], "cf": lv["crest_factor_db"], "plr": report["dynamics"]["plr_db"],
                "corr": st["correlation"] if st else None, "fc": len(report["findings"]),
                "rep": db.Jsonb(report), "wf": wf_key, "dx": db.Jsonb(diagnosis),
            },
        ).fetchone()
        report_id = row["id"]
        conn.execute("delete from audiolab.mix_recommendations where report_id = %s", (report_id,))
        for r in diagnosis["recommendations"]:
            conn.execute(
                """insert into audiolab.mix_recommendations
                   (owner_id, report_id, rec_key, issue_type, severity, freq_low_hz, freq_high_hz, parameter,
                    measured_value, threshold_value, unit, explanation, recommendation, suggested_correction, details)
                   values (%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s)""",
                (job["owner_id"], report_id, r["key"], r["issue_type"], r["severity"], r["freq_low_hz"],
                 r["freq_high_hz"], r["parameter"], r["measured_value"], r["threshold_value"], r["unit"],
                 r["explanation"], r["recommendation"],
                 db.Jsonb(r["suggested_correction"]) if r["suggested_correction"] else None,
                 db.Jsonb({"title": r["title"], "times_seconds": r.get("times_seconds")})),
            )
    _update(job["id"], settings_hash=s.hash())
    return {"id": report_id, "report": report, "diagnosis": diagnosis}


def run_analysis(job_id: str) -> str:
    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        buf = _decode_checked(storage, settings, f)
        _update(job["id"], stage="analyzing", progress=0.1)

        def progress(stage: str, frac: float) -> None:
            _update(job["id"], stage=stage, progress=round(0.1 + 0.75 * frac, 3))

        out = _analyze_and_store(storage, job, f, buf, progress)
        return {"report_id": str(out["id"]), "recommendations": len(out["diagnosis"]["recommendations"])}

    return _run(job_id, "analysis", body)


# -------------------------------------------------------------- processing
def _load_chain(job: dict) -> tuple[dict, list[dict]]:
    chain_id = (job["params"] or {}).get("chain_id")
    row = db.one("select * from audiolab.processing_chains where id = %s and owner_id = %s",
                 (chain_id, job["owner_id"]))
    if row is None or str(row["source_file_id"]) != str(job["audio_file_id"]):
        raise JobError("chain_not_found", "The processing chain was not found for this file.")
    chain = normalize_chain(row["chain"])
    if row["chain_hash"] and row["chain_hash"] != chain_hash(chain):
        raise JobError("chain_changed", "The chain does not match its saved fingerprint.")
    return row, chain


def _measure(x: np.ndarray, sr: int) -> dict:
    b = subblock_bounds(x.shape[0], sr)
    ld = measure_loudness(x, sr)
    tp = measure_true_peak(x, sr, b)
    peak = float(np.max(np.abs(x))) if x.size else 0.0
    return {"integrated_lufs": None if ld.integrated_lufs is None else round(ld.integrated_lufs, 2),
            "true_peak_dbtp": None if tp.true_peak_dbtp is None else round(tp.true_peak_dbtp, 2),
            "sample_peak_dbfs": round(20 * np.log10(peak), 2) if peak > 0 else None}


def _wav_float32(x: np.ndarray, sr: int) -> bytes:
    bio = io.BytesIO()
    sf.write(bio, x.astype(np.float32), sr, format="WAV", subtype="FLOAT")
    return bio.getvalue()


def _check_render(x: np.ndarray, y: np.ndarray) -> None:
    if y.shape != x.shape:
        raise JobError("render_invalid", "The processed audio does not have the same length and channels.")
    if not np.all(np.isfinite(y)):
        raise JobError("render_invalid", "The processed audio contains invalid samples.")


def run_preview(job_id: str) -> str:
    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        row, chain = _load_chain(job)
        p = job["params"] or {}
        buf = _decode_checked(storage, settings, f)
        sr, n = buf.sample_rate, buf.frames
        dur = min(float(p.get("duration_seconds", PREVIEW_MAX_SECONDS)), PREVIEW_MAX_SECONDS)
        start = max(0.0, min(float(p.get("start_seconds", 0.0)), max(0.0, n / sr - dur)))
        a = int(round(start * sr))
        b = min(n, a + int(round(dur * sr)))
        lo = max(0, a - int(PRE_ROLL_SECONDS * sr))
        hi = min(n, b + int(POST_ROLL_SECONDS * sr))
        _update(job["id"], stage="processing", progress=0.3)
        seg = buf.samples[lo:hi]
        out, infos = render_chain(seg, sr, chain)
        _check_render(seg, out)
        orig = buf.samples[a:b]
        proc = out[a - lo: b - lo]
        _update(job["id"], stage="measuring", progress=0.8)
        mo, mp = _measure(orig, sr), _measure(proc, sr)
        base = f"u/{job['owner_id']}/p/{f['project_id']}/previews/{job['id']}"
        storage.put_bytes(f"{base}.original.wav", _wav_float32(orig, sr))
        storage.put_bytes(f"{base}.processed.wav", _wav_float32(proc, sr))
        match = None
        if mo["integrated_lufs"] is not None and mp["integrated_lufs"] is not None:
            match = round(mo["integrated_lufs"] - mp["integrated_lufs"], 2)
        return {"chain_id": str(row["id"]), "chain_hash": chain_hash(chain), "start_seconds": round(start, 3),
                "duration_seconds": round((b - a) / sr, 3), "original_key": f"{base}.original.wav",
                "processed_key": f"{base}.processed.wav", "original": mo, "processed": mp,
                "loudness_match_db": match, "modules": infos}

    return _run(job_id, "preview", body)


COMPARE_FIELDS = [
    ("integrated_lufs", "loudness", "integrated_lufs"),
    ("true_peak_dbtp", "peaks", "true_peak_dbtp"),
    ("loudness_range_lu", "loudness", "loudness_range_lu"),
    ("crest_factor_db", "levels", "crest_factor_db"),
    ("correlation", "stereo", "correlation"),
    ("low_band_correlation", "stereo", "low_band_correlation"),
]


def _compare(before: dict, after: dict, dx_before: dict | None, dx_after: dict) -> dict:
    metrics = {}
    for name, sec, key in COMPARE_FIELDS:
        bv = (before.get(sec) or {}).get(key)
        av = (after.get(sec) or {}).get(key)
        metrics[name] = {"before": bv, "after": av,
                         "change": None if bv is None or av is None else round(av - bv, 2)}
    issues = []
    after_by_param = {r["parameter"]: r for r in dx_after["recommendations"] if r.get("parameter")}
    for r in (dx_before or {}).get("recommendations", []):
        a = after_by_param.get(r.get("parameter"))
        issues.append({"issue_type": r["issue_type"], "title": r["title"], "parameter": r.get("parameter"),
                       "unit": r.get("unit"), "before": r.get("measured_value"),
                       "after": a.get("measured_value") if a else None,
                       "still_flagged": a is not None})
    return {"metrics": metrics, "issues": issues,
            "new_issues": [{"issue_type": r["issue_type"], "title": r["title"]}
                           for r in dx_after["recommendations"]
                           if r.get("parameter") not in {x.get("parameter") for x in (dx_before or {}).get("recommendations", [])}]}


def _store_processed(storage, job: dict, f: dict, buf: AudioBuffer, y: np.ndarray, *, role: str, folder: str,
                     name: str, chain_id, progress_from: float = 0.5) -> dict:
    """Writes processed audio as 32-bit float WAV, reads it back and checks it is
    exactly what was computed, registers it as a new file (the source is never
    touched) and analyses it like any upload."""
    y32 = y.astype(np.float32)
    _update(job["id"], stage="writing", progress=progress_from)
    new_id = uuid.uuid4()
    key = f"u/{job['owner_id']}/p/{f['project_id']}/{folder}/{new_id}.wav"
    storage.put_bytes(key, _wav_float32(y, buf.sample_rate))
    with storage.local_copy(key) as path:
        back, sr_back = sf.read(str(path), dtype="float32", always_2d=True)
        digest, size = sha256_of(path)
    if sr_back != buf.sample_rate or back.shape != y32.shape or not np.array_equal(back, y32):
        raise JobError("render_invalid", "The stored render does not match the processed audio.")
    db.execute(
        """insert into audiolab.audio_files
           (id, owner_id, project_id, role, parent_file_id, chain_id, storage_key, original_filename,
            declared_size_bytes, size_bytes, sha256, format, codec, sample_rate, channels, bit_depth,
            duration_seconds, status)
           values (%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, 'wav', 'pcm_f32le', %s, %s, 32, %s, 'ready')""",
        (new_id, job["owner_id"], f["project_id"], role, f["id"], chain_id, key, name[:255], size, size, digest,
         buf.sample_rate, buf.channels, buf.frames / buf.sample_rate),
    )
    new_file = db.one("select * from audiolab.audio_files where id = %s", (new_id,))
    start = progress_from + 0.1
    _update(job["id"], stage="measuring", progress=start)
    rendered = AudioBuffer(samples=back.astype(np.float64), sample_rate=buf.sample_rate, probe=None)

    def progress(stage: str, frac: float) -> None:
        _update(job["id"], stage=f"measuring: {stage}", progress=round(start + (0.95 - start) * frac, 3))

    stored = _analyze_and_store(storage, job, new_file, rendered, progress)
    rep = stored["report"]
    validation = {
        "same_length": rendered.frames == buf.frames,
        "same_channels": rendered.channels == buf.channels,
        "same_sample_rate": rendered.sample_rate == buf.sample_rate,
        "stored_bit_exact": True,
        "report_valid": rep["validation"]["passed"],
        "above_full_scale": bool(rep["peaks"]["sample_peak_dbfs"] is not None and rep["peaks"]["sample_peak_dbfs"] > 0),
    }
    return {"id": new_id, "stored": stored, "validation": validation}


def _latest_report(f: dict, owner_id) -> dict | None:
    return db.one(
        "select report, diagnosis from audiolab.analysis_reports where audio_file_id = %s and owner_id = %s "
        "and dsp_version = %s order by created_at desc limit 1", (f["id"], owner_id, DSP_VERSION))


def run_render(job_id: str) -> str:
    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        row, chain = _load_chain(job)
        buf = _decode_checked(storage, settings, f)
        before = _latest_report(f, job["owner_id"])
        _update(job["id"], stage="processing", progress=0.15)
        y, infos = render_chain(buf.samples, buf.sample_rate, chain)
        _check_render(buf.samples, y)
        base = f["original_filename"].rsplit(".", 1)[0]
        out = _store_processed(storage, job, f, buf, y, role="render", folder="renders",
                               name=f"{base} ({row['name'] or 'processed'}).wav", chain_id=row["id"])
        stored, validation = out["stored"], out["validation"]
        warnings = []
        if validation["above_full_scale"]:
            warnings.append("The render has peaks above 0 dBFS. It is stored as 32-bit float, so nothing is clipped "
                            "yet, but lower the gain or add the limiter before exporting to 16/24-bit or MP3.")
        return {"render_file_id": str(out["id"]), "report_id": str(stored["id"]), "chain_id": str(row["id"]),
                "chain_hash": chain_hash(chain), "validation": validation, "warnings": warnings, "modules": infos,
                "comparison": _compare(before["report"], stored["report"], before["diagnosis"], stored["diagnosis"])
                if before else None}

    return _run(job_id, "render", body)


# ------------------------------------------------------------------ master
def run_master(job_id: str) -> str:
    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        p = job["params"] or {}
        row = db.one("select * from audiolab.processing_chains where id = %s and owner_id = %s",
                     (p.get("chain_id"), job["owner_id"]))
        if row is None:
            raise JobError("chain_missing", "The mastering settings were deleted.")
        s = normalize_settings(p.get("target_lufs"), p.get("ceiling_dbtp"), p.get("chain", []),
                               p.get("limiter_release_ms", 80.0))
        buf = _decode_checked(storage, settings, f)
        before = _latest_report(f, job["owner_id"])
        _update(job["id"], stage="mastering", progress=0.1)

        def progress(i: int) -> None:
            _update(job["id"], stage=f"mastering: loudness pass {i}", progress=round(min(0.1 + 0.07 * i, 0.45), 3))

        try:
            y, rep = master(buf.samples, buf.sample_rate, s, progress)
        except MasterError as e:
            raise JobError(e.code, e.message) from e
        if not rep["checks"]["true_peak_under_ceiling"] or not rep["checks"]["finite"]:
            raise JobError("master_invalid", "The master did not pass its checks (true peak or invalid samples); "
                           "nothing was saved.")
        base = f["original_filename"].rsplit(".", 1)[0]
        label = p.get("profile_name") or "Custom"
        safe = re.sub(r"[\\/:*?\"<>|]+", "-", label)
        out = _store_processed(storage, job, f, buf, y, role="master", folder="masters",
                               name=f"{base} (Master {safe} {s.target_lufs:g} LUFS).wav", chain_id=row["id"])
        stored, validation = out["stored"], out["validation"]
        # the stored file is measured again by the analyzer: it must agree with the mastering report
        a = stored["report"]
        validation["analysis_agrees_lufs"] = bool(
            a["loudness"]["integrated_lufs"] is not None
            and abs(a["loudness"]["integrated_lufs"] - rep["achieved_lufs"]) <= 0.05)
        validation["analysis_true_peak_under_ceiling"] = bool(
            a["peaks"]["true_peak_dbtp"] is not None and a["peaks"]["true_peak_dbtp"] <= s.ceiling_dbtp + 0.05)
        return {"master_file_id": str(out["id"]), "report_id": str(stored["id"]), "chain_id": str(row["id"]),
                "profile": p.get("profile"), "profile_name": label, "master": rep, "validation": validation,
                "comparison": _compare(before["report"], a, before["diagnosis"], stored["diagnosis"])
                if before else None}

    return _run(job_id, "master", body)


# ------------------------------------------------------------------- export
def run_export(job_id: str) -> str:
    import tempfile
    from pathlib import Path

    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        fmt = (job["params"] or {}).get("format")
        if fmt not in FORMATS:
            raise JobError("format", "Unknown export format.")
        spec = FORMATS[fmt]
        buf = _decode_checked(storage, settings, f)
        _update(job["id"], stage="encoding", progress=0.3)
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / f"export.{spec['ext']}"
            exp = write_export(buf.samples, buf.sample_rate, fmt, out, seed=int(uuid.UUID(str(job["id"])).int % (2**32)))
            _update(job["id"], stage="verifying", progress=0.6)
            v = verify_export(buf.samples, buf.sample_rate, exp)
            if not v["passed"]:
                failed = [k for k, val in v["checks"].items() if val is False]
                raise JobError("export_invalid", "The exported file did not match the source: " + ", ".join(failed))
            new_id = uuid.uuid4()
            key = f"u/{job['owner_id']}/p/{f['project_id']}/exports/{new_id}.{spec['ext']}"
            storage.put_bytes(key, out.read_bytes())
            with storage.local_copy(key) as path:
                digest, size = sha256_of(path)
        base = f["original_filename"].rsplit(".", 1)[0]
        tag = {"wav32f": "32f", "wav24": "24bit", "wav16": "16bit", "flac24": "24bit", "flac16": "16bit",
               "mp3_320": "320k"}[fmt]
        name = f"{base} [{tag}].{spec['ext']}"[-255:]
        codec = {"wav32f": "pcm_f32le", "wav24": "pcm_s24le", "wav16": "pcm_s16le"}.get(fmt, spec["format"])
        db.execute(
            """insert into audiolab.audio_files
               (id, owner_id, project_id, role, parent_file_id, chain_id, storage_key, original_filename,
                declared_size_bytes, size_bytes, sha256, format, codec, sample_rate, channels, bit_depth,
                duration_seconds, status)
               values (%s, %s, %s, 'export', %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s, 'ready')""",
            (new_id, job["owner_id"], f["project_id"], f["id"], f.get("chain_id"), key, name, size, size, digest,
             spec["format"], codec, v["sample_rate"], buf.channels, v["bit_depth"], v["frames"] / v["sample_rate"]),
        )
        db.execute(
            """insert into audiolab.export_history
               (owner_id, project_id, chain_id, render_file_id, format, sample_rate, bit_depth, integrated_lufs,
                true_peak_dbtp, validation, validated)
               values (%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, true)""",
            (job["owner_id"], f["project_id"], f.get("chain_id"), new_id, spec["format"], v["sample_rate"],
             v["bit_depth"], v["export"]["integrated_lufs"], v["export"]["true_peak_dbtp"], db.Jsonb(v)),
        )
        return {"export_file_id": str(new_id), "filename": download_name(name, "export"), "format": fmt, "label": spec["label"],
                "validation": v}

    return _run(job_id, "export", body)


# ------------------------------------------------------------------- room
ROOM_MAX_SECONDS = 120.0


def run_room_analysis(job_id: str) -> str:
    """Measurement upload -> room profile (response, resonances, decay, monitoring correction)."""
    settings = get_settings()
    storage = make_storage(settings)

    def body(job, f):
        if f is None or f["role"] != "room_measurement":
            raise JobError("not_a_measurement", "This file is not a room measurement.")
        buf = _decode_checked(storage, settings, f)
        if buf.duration_seconds > ROOM_MAX_SECONDS:
            raise JobError("too_long", "A measurement lasts under two minutes: record only the sweep file.")
        _update(job["id"], stage="measuring the room", progress=0.3)
        try:
            rep = analyse_room(buf.samples, buf.sample_rate)
        except RoomError as e:
            raise JobError(e.code, e.message) from e
        correction = {"type": "peaking_cuts", "band_hz": rep["band_hz"], "monitoring_only": True,
                      "channels": {k: c["filters"] for k, c in rep["channels"].items()}}
        name = ((job["params"] or {}).get("name") or f["original_filename"])[:200]
        row = db.one(
            """insert into audiolab.room_profiles (owner_id, name, measurement_file_id, response, correction)
               values (%s, %s, %s, %s, %s) returning id""",
            (job["owner_id"], name, f["id"], db.Jsonb(rep), db.Jsonb(correction)))
        return {"room_profile_id": str(row["id"]), "warnings": rep["warnings"],
                "filters": sum(len(v) for v in correction["channels"].values())}

    return _run(job_id, "room_analysis", body)
