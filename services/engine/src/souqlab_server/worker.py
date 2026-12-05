"""DSP worker: runs analysis jobs.

A job reaches `succeeded` only after the report passed `validate_report` and
both the report and the waveform were stored. Any exception marks the job
`failed` with a reason the user can read; nothing partial is shown as done.
"""

from __future__ import annotations

import json
import logging
import traceback
from datetime import datetime, timezone

from souqlab_dsp import DSP_VERSION, AnalysisSettings, UnsupportedAudioError, analyze, decode

from . import db
from .config import get_settings
from .storage import make_storage

log = logging.getLogger("souqlab.worker")


def _now() -> datetime:
    return datetime.now(timezone.utc)


def _update(job_id: str, **fields) -> None:
    sets = ", ".join(f"{k} = %({k})s" for k in fields)
    db.execute(f"update audiolab.processing_jobs set {sets} where id = %(id)s", {**fields, "id": job_id})


def run_analysis(job_id: str) -> str:
    settings = get_settings()
    storage = make_storage(settings)
    job = db.one("select * from audiolab.processing_jobs where id = %s", (job_id,))
    if job is None:
        log.warning("job %s not found", job_id)
        return "missing"
    if job["status"] not in ("queued", "running"):
        return job["status"]
    f = db.one("select * from audiolab.audio_files where id = %s and owner_id = %s",
               (job["audio_file_id"], job["owner_id"]))
    s = AnalysisSettings()
    _update(job_id, status="running", stage="decoding", progress=0.05, started_at=_now(),
            dsp_version=DSP_VERSION, settings_hash=s.hash())
    try:
        if f is None or f["status"] != "ready":
            raise UnsupportedAudioError("not_ready", "The audio file is not ready.")

        def progress(stage: str, frac: float) -> None:
            _update(job_id, stage=stage, progress=round(0.1 + 0.8 * frac, 3))

        with storage.local_copy(f["storage_key"]) as path:
            buf = decode(path, max_duration_seconds=settings.max_duration_seconds)
        # decoded audio must match what the upload probe recorded
        if buf.sample_rate != f["sample_rate"] or buf.channels != f["channels"]:
            raise UnsupportedAudioError("decode_mismatch", "Decoded audio does not match the uploaded file.")
        _update(job_id, stage="analyzing", progress=0.1)
        report = analyze(buf, s, progress=progress)
        waveform = report.pop("_waveform")
        if not report["validation"]["passed"]:
            raise RuntimeError("Report failed validation: " + "; ".join(report["validation"]["errors"]))

        _update(job_id, stage="saving", progress=0.95)
        wf_key = f["storage_key"].replace("/originals/", "/derived/").rsplit(".", 1)[0] + f".{s.hash()}.waveform.json"
        storage.put_bytes(wf_key, json.dumps(waveform, separators=(",", ":")).encode())
        pk, ld, lv, st = report["peaks"], report["loudness"], report["levels"], report["stereo"]
        db.execute(
            """insert into audiolab.analysis_reports
               (owner_id, audio_file_id, job_id, schema_version, dsp_version, settings_hash, integrated_lufs,
                loudness_range_lu, true_peak_dbtp, sample_peak_dbfs, rms_dbfs, crest_factor_db, plr_db,
                correlation, finding_count, report, waveform_key)
               values (%(owner)s, %(file)s, %(job)s, %(sv)s, %(dv)s, %(sh)s, %(il)s, %(lra)s, %(tp)s, %(sp)s,
                       %(rms)s, %(cf)s, %(plr)s, %(corr)s, %(fc)s, %(rep)s, %(wf)s)
               on conflict (audio_file_id, dsp_version, settings_hash) do update set
                 job_id = excluded.job_id, report = excluded.report, waveform_key = excluded.waveform_key,
                 created_at = now()""",
            {
                "owner": job["owner_id"], "file": f["id"], "job": job_id, "sv": report["schema_version"],
                "dv": report["dsp_version"], "sh": report["settings_hash"], "il": ld["integrated_lufs"],
                "lra": ld["loudness_range_lu"], "tp": pk["true_peak_dbtp"], "sp": pk["sample_peak_dbfs"],
                "rms": lv["rms_dbfs"], "cf": lv["crest_factor_db"], "plr": report["dynamics"]["plr_db"],
                "corr": st["correlation"] if st else None, "fc": len(report["findings"]),
                "rep": db.Jsonb(report), "wf": wf_key,
            },
        )
        _update(job_id, status="succeeded", stage="done", progress=1.0, finished_at=_now())
        return "succeeded"
    except UnsupportedAudioError as e:
        _update(job_id, status="failed", stage="failed", error_code=e.code, error_message=e.message,
                finished_at=_now())
        return "failed"
    except Exception as e:  # noqa: BLE001
        log.error("analysis job %s failed: %s\n%s", job_id, e, traceback.format_exc())
        _update(job_id, status="failed", stage="failed", error_code="analysis_error",
                error_message="Analysis failed. The error was logged; no result was saved.", finished_at=_now())
        return "failed"
