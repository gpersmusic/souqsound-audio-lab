"""Audio Lab job API.

The API never runs DSP. It authenticates the user, hands out storage URLs,
validates uploads (size, checksum, real format via ffprobe), creates jobs and
reports their state. Analysis runs in the worker.
"""

from __future__ import annotations

import functools
import io
import json
import re
import uuid
from pathlib import PurePosixPath

from fastapi import Depends, FastAPI, HTTPException, Request
from fastapi.exceptions import RequestValidationError
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse, Response
from pydantic import BaseModel, Field
import soundfile as sf

import souqlab_dsp
from souqlab_dsp import DSP_VERSION, UnsupportedAudioError, correction_chain, masking, probe
from souqlab_dsp.master import PROFILES, normalize_settings, profile_catalog, settings_hash
from souqlab_dsp import room as room_dsp
from souqlab_dsp.reference import compare as compare_reference
from souqlab_dsp.process import ChainError, chain_hash, module_catalog, normalize_chain

from . import billing, db, plugin_license, plugins
from .ratelimit import client_ip, hit, limit_ip, limit_user
from .auth import User, current_user
from .config import get_settings
from .jobs import enqueue
from .naming import download_name
from .storage import LocalStorage, StorageError, make_storage, sha256_of

ALLOWED_EXTENSIONS = {".wav", ".wave", ".aif", ".aiff", ".flac", ".mp3"}

settings = get_settings()
storage = make_storage(settings)
app = FastAPI(title="Souqsound Audio Lab API", version="0.2.0")
app.add_middleware(
    CORSMiddleware,
    allow_origins=settings.cors_origins,
    allow_methods=["GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"],
    allow_headers=["Authorization", "Content-Type", "Range"],
    expose_headers=["Content-Range", "Accept-Ranges", "Content-Length", "Content-Disposition"],
)

# Every address gets at most this many API calls a minute (the pages poll job status
# every second or two, so this leaves plenty of room for normal use).
GLOBAL_PER_IP_PER_MINUTE = 900
MAX_ACTIVE_JOBS = 6  # queued or running jobs per account; protects the single worker


@app.middleware("http")
async def global_rate_limit(request: Request, call_next):
    if request.url.path.startswith("/v1/") and request.url.path != "/v1/health":
        try:
            hit("ip", client_ip(request), GLOBAL_PER_IP_PER_MINUTE)
        except HTTPException as exc:
            return JSONResponse(status_code=exc.status_code, content={"error": exc.detail}, headers=exc.headers)
    response = await call_next(request)
    response.headers.setdefault("X-Content-Type-Options", "nosniff")
    response.headers.setdefault("Referrer-Policy", "no-referrer")
    if request.url.path.startswith("/v1/") and response.headers.get("content-type", "").startswith("application/json"):
        response.headers.setdefault("Cache-Control", "no-store")
    return response


def err(status: int, code: str, message: str, details: dict | None = None):
    return HTTPException(status_code=status, detail={"code": code, "message": message, "details": details or {}})


@app.exception_handler(HTTPException)
async def http_error(_req: Request, exc: HTTPException):
    d = exc.detail if isinstance(exc.detail, dict) else {"code": "error", "message": str(exc.detail)}
    return JSONResponse(status_code=exc.status_code, content={"error": d}, headers=getattr(exc, "headers", None))


@app.exception_handler(RequestValidationError)
async def validation_error(_req: Request, exc: RequestValidationError):
    return JSONResponse(
        status_code=422,
        content={"error": {"code": "invalid_request", "message": "Invalid request", "details": {"errors": exc.errors()}}},
    )


def ensure_user(user: User) -> None:
    db.execute("insert into audiolab.users (id) values (%s) on conflict (id) do nothing", (user.id,))


def owned_project(user: User, project_id: uuid.UUID) -> dict:
    row = db.one("select * from audiolab.projects where id = %s and owner_id = %s", (project_id, user.id))
    if not row:
        raise err(404, "not_found", "Project not found")
    return row


def owned_file(user: User, file_id: uuid.UUID) -> dict:
    row = db.one("select * from audiolab.audio_files where id = %s and owner_id = %s", (file_id, user.id))
    if not row or row["status"] == "deleted":
        raise err(404, "not_found", "Audio file not found")
    return row


def job_out(row: dict) -> dict:
    keys = ["id", "audio_file_id", "kind", "status", "stage", "progress", "error_code", "error_message",
            "dsp_version", "created_at", "started_at", "finished_at"]
    return {k: (str(row[k]) if k in ("id", "audio_file_id") else row[k]) for k in keys}


# ------------------------------------------------------------------ health
@app.get("/v1/health")
def health():
    # public: says only whether the service is up (no versions, they help attackers)
    db.one("select 1 as ok")
    return {"status": "ok"}


# ---------------------------------------------------------------- projects
class ProjectIn(BaseModel):
    name: str = Field(min_length=1, max_length=200)
    genre: str | None = Field(default=None, max_length=80)


@app.post("/v1/projects", status_code=201, dependencies=[Depends(limit_user("projects", 30))])
def create_project(body: ProjectIn, user: User = Depends(current_user)):
    ensure_user(user)
    row = db.one(
        "insert into audiolab.projects (owner_id, name, genre) values (%s, %s, %s) returning id, name, genre, created_at",
        (user.id, body.name.strip(), body.genre),
    )
    return {**row, "id": str(row["id"])}


# ----------------------------------------------------------------- uploads
class UploadIn(BaseModel):
    filename: str = Field(min_length=1, max_length=255)
    size_bytes: int = Field(gt=0)
    role: str = Field(default="original", pattern="^(original|reference)$")


@app.post("/v1/projects/{project_id}/uploads", status_code=201, dependencies=[Depends(limit_user("uploads", 30))])
def create_upload(project_id: uuid.UUID, body: UploadIn, user: User = Depends(current_user)):
    ensure_user(user)
    owned_project(user, project_id)
    return _register_upload(user, project_id, body.role, _upload_name(body.filename, body.size_bytes), body.size_bytes)


def _upload_name(filename: str, size_bytes: int) -> str:
    name = PurePosixPath(filename.replace("\\", "/")).name
    if PurePosixPath(name).suffix.lower() not in ALLOWED_EXTENSIONS:
        raise err(415, "unsupported_format", "Upload a WAV, AIFF, FLAC or MP3 file.")
    if size_bytes > settings.max_upload_bytes:
        raise err(413, "too_large", f"Files up to {settings.max_upload_bytes // (1024 ** 2)} MB are supported.")
    return name


def _register_upload(user: User, project_id, role: str, name: str, size_bytes: int) -> dict:
    ext = PurePosixPath(name).suffix.lower()
    file_id = uuid.uuid4()
    folder = {"reference": "references", "room_measurement": "room"}.get(role, "originals")
    key = f"u/{user.id}/p/{project_id}/{folder}/{file_id}{ext}"
    db.execute(
        """insert into audiolab.audio_files
           (id, owner_id, project_id, role, storage_key, original_filename, declared_size_bytes)
           values (%s, %s, %s, %s, %s, %s, %s)""",
        (file_id, user.id, project_id, role, key, name, size_bytes),
    )
    if role == "reference":
        db.execute(
            "insert into audiolab.reference_tracks (owner_id, project_id, audio_file_id, title) values (%s, %s, %s, %s)",
            (user.id, project_id, file_id, PurePosixPath(name).stem[:200]))
    return {"audio_file_id": str(file_id), "upload": storage.presign_put(key, size_bytes)}


@app.post("/v1/audio-files/{file_id}/complete")
def complete_upload(file_id: uuid.UUID, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    if f["status"] != "awaiting_upload":
        raise err(409, "already_completed", "This upload was already completed.")
    if not storage.exists(f["storage_key"]):
        raise err(400, "missing_upload", "The file has not been uploaded yet.")

    def reject(code: str, message: str):
        db.execute(
            "update audiolab.audio_files set status='rejected', rejection_code=%s, rejection_message=%s where id=%s",
            (code, message, file_id),
        )
        raise err(422, code, message)

    with storage.local_copy(f["storage_key"]) as path:
        digest, size = sha256_of(path)
        if size != f["declared_size_bytes"]:
            reject("size_mismatch", "The uploaded file is not the size that was declared.")
        try:
            info = probe(path, max_duration_seconds=settings.max_duration_seconds)
        except UnsupportedAudioError as e:
            reject(e.code, e.message)
    db.execute(
        """update audiolab.audio_files set status='ready', size_bytes=%s, sha256=%s, format=%s, codec=%s,
           sample_rate=%s, channels=%s, bit_depth=%s, duration_seconds=%s where id=%s""",
        (size, digest, info.format, info.codec, info.sample_rate, info.channels, info.bit_depth,
         info.duration_seconds, file_id),
    )
    job = (_new_job(user, file_id, "room_analysis", {"name": PurePosixPath(f["original_filename"]).stem[:200]})
           if f["role"] == "room_measurement" else _new_analysis_job(user, file_id))
    return {"audio_file_id": str(file_id), "format": info.format, "sample_rate": info.sample_rate,
            "channels": info.channels, "bit_depth": info.bit_depth, "duration_seconds": info.duration_seconds,
            "job": job_out(job)}


def _new_job(user: User, file_id, kind: str = "analysis", params: dict | None = None) -> dict:
    active = db.one("select count(*) as n from audiolab.processing_jobs where owner_id = %s "
                    "and status in ('queued', 'running') and created_at > now() - interval '2 hours'", (user.id,))["n"]
    if active >= MAX_ACTIVE_JOBS:
        raise err(429, "too_many_jobs", "Plusieurs traitements sont déjà en cours. Attends qu’ils se terminent.")
    job = db.one(
        "insert into audiolab.processing_jobs (owner_id, audio_file_id, kind, params) values (%s, %s, %s, %s) returning *",
        (user.id, file_id, kind, db.Jsonb(params or {})),
    )
    try:
        enqueue(kind, str(job["id"]))
    except Exception:
        db.execute(
            "update audiolab.processing_jobs set status='failed', error_code='queue_unavailable', "
            "error_message='The processing queue is not reachable.', finished_at=now() where id=%s",
            (job["id"],),
        )
        raise err(503, "queue_unavailable", "The processing queue is not reachable.")
    return job


def _new_analysis_job(user: User, file_id) -> dict:
    return _new_job(user, file_id, "analysis")


@app.post("/v1/audio-files/{file_id}/analyze", status_code=202)
def reanalyze(file_id: uuid.UUID, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready for analysis.")
    return job_out(_new_analysis_job(user, file_id))


@app.get("/v1/audio-files/{file_id}/stream")
def stream_url(file_id: uuid.UUID, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready.")
    return {"url": storage.presign_get(f["storage_key"])}


@app.get("/v1/audio-files/{file_id}/download")
def download_url(file_id: uuid.UUID, user: User = Depends(current_user)):
    """Link to the stored file as it is (an upload, or a render as 32-bit float WAV).

    Renders and exports download as "souqsoundlab - <song file name>"."""
    f = owned_file(user, file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready.")
    if f["role"] in ("render", "master"):
        _billing_check(user, "download_processed", f=f)
    name = download_name(f["original_filename"], f["role"])
    return {"url": storage.presign_get(f["storage_key"], download_name=name), "filename": name,
            "format": f["format"], "bit_depth": f["bit_depth"], "size_bytes": f["size_bytes"]}


class ExportIn(BaseModel):
    format: str = Field(pattern="^(wav32f|wav24|wav16|flac24|flac16|mp3_320)$")


@app.post("/v1/audio-files/{file_id}/exports", status_code=202)
def export_file(file_id: uuid.UUID, body: ExportIn, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready.")
    _billing_check(user, "export", body.format, f=f)
    return job_out(_new_job(user, f["id"], "export", {"format": body.format}))


@app.get("/v1/audio-files/{file_id}/waveform")
def waveform(file_id: uuid.UUID, user: User = Depends(current_user)):
    owned_file(user, file_id)
    rep = db.one(
        "select waveform_key from audiolab.analysis_reports where audio_file_id=%s and owner_id=%s "
        "order by created_at desc limit 1",
        (file_id, user.id),
    )
    if not rep or not rep["waveform_key"]:
        raise err(404, "not_found", "No waveform yet. It is created by the analysis.")
    return JSONResponse(content=json.loads(storage.get_bytes(rep["waveform_key"])))


@app.get("/v1/jobs/{job_id}")
def get_job(job_id: uuid.UUID, user: User = Depends(current_user)):
    row = db.one("select * from audiolab.processing_jobs where id=%s and owner_id=%s", (job_id, user.id))
    if not row:
        raise err(404, "not_found", "Job not found")
    out = job_out(row)
    out["params"] = row["params"]
    if row["status"] == "succeeded":
        rep = db.one("select id from audiolab.analysis_reports where job_id=%s order by created_at desc limit 1",
                     (job_id,))
        out["report_id"] = str(rep["id"]) if rep else None
        res = dict(row["result"] or {})
        for k in ("original_key", "processed_key"):
            if k in res:
                res[k.replace("_key", "_url")] = storage.presign_get(res.pop(k))
        out["result"] = res
    return out


@app.get("/v1/reports/{report_id}")
def get_report(report_id: uuid.UUID, user: User = Depends(current_user)):
    row = db.one("select * from audiolab.analysis_reports where id=%s and owner_id=%s", (report_id, user.id))
    if not row:
        raise err(404, "not_found", "Report not found")
    return {"id": str(row["id"]), "audio_file_id": str(row["audio_file_id"]), "created_at": row["created_at"],
            "report": row["report"], "diagnosis": row["diagnosis"]}


# ---------------------------------------------------------------- Mix Doctor
def _latest_report(user: User, file_id) -> dict:
    rep = db.one(
        "select * from audiolab.analysis_reports where audio_file_id=%s and owner_id=%s and dsp_version=%s "
        "order by created_at desc limit 1", (file_id, user.id, DSP_VERSION))
    if not rep or rep["diagnosis"] is None:
        raise err(409, "needs_analysis", "This file needs a fresh analysis before Mix Doctor can use it.")
    return rep


class RecStatusIn(BaseModel):
    status: str = Field(pattern="^(open|applied|dismissed)$")


@app.patch("/v1/recommendations/{rec_id}")
def set_recommendation_status(rec_id: uuid.UUID, body: RecStatusIn, user: User = Depends(current_user)):
    row = db.one("update audiolab.mix_recommendations set status=%s where id=%s and owner_id=%s returning id, status",
                 (body.status, rec_id, user.id))
    if not row:
        raise err(404, "not_found", "Recommendation not found")
    return {"id": str(row["id"]), "status": row["status"]}


class SuggestIn(BaseModel):
    recommendation_ids: list[uuid.UUID] | None = None


@app.post("/v1/audio-files/{file_id}/suggested-chain")
def suggested_chain(file_id: uuid.UUID, body: SuggestIn, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    rep = _latest_report(user, f["id"])
    rows = db.all_rows(
        "select id, issue_type, suggested_correction from audiolab.mix_recommendations "
        "where report_id=%s and owner_id=%s and suggested_correction is not null and status <> 'dismissed'",
        (rep["id"], user.id))
    if body.recommendation_ids is not None:
        wanted = {str(i) for i in body.recommendation_ids}
        rows = [r for r in rows if str(r["id"]) in wanted]
    chain = normalize_chain(correction_chain([{**r, "id": str(r["id"])} for r in rows]))
    return {"report_id": str(rep["id"]), "chain": chain}


@app.get("/v1/modules")
def modules(_user: User = Depends(current_user)):
    return {"dsp_version": DSP_VERSION, "modules": module_catalog()}


class MaskingIn(BaseModel):
    file_a: uuid.UUID
    file_b: uuid.UUID


@app.post("/v1/masking")
def masking_check(body: MaskingIn, user: User = Depends(current_user)):
    fa, fb = owned_file(user, body.file_a), owned_file(user, body.file_b)
    ra, rb = _latest_report(user, fa["id"]), _latest_report(user, fb["id"])
    try:
        out = masking(ra["report"], rb["report"])
    except ValueError as e:
        raise err(422, "incomparable", str(e))
    return {"file_a": str(fa["id"]), "file_b": str(fb["id"]), **out}


# ---------------------------------------------------------------- reference
class ReferenceIn(BaseModel):
    mix_file_id: uuid.UUID
    reference_file_id: uuid.UUID
    match_amount: float = Field(default=0.5, ge=0.0, le=1.0)


@app.post("/v1/reference/compare")
def reference_compare(body: ReferenceIn, user: User = Depends(current_user)):
    fm, fr = owned_file(user, body.mix_file_id), owned_file(user, body.reference_file_id)
    rm, rr = _latest_report(user, fm["id"]), _latest_report(user, fr["id"])
    try:
        out = compare_reference(rm["report"], rr["report"], match_amount=body.match_amount)
    except ValueError as e:
        raise err(422, "incomparable", str(e))
    return {"mix_file_id": str(fm["id"]), "reference_file_id": str(fr["id"]),
            "mix_name": fm["original_filename"], "reference_name": fr["original_filename"], **out}


# ------------------------------------------------------------------- chains
class ChainIn(BaseModel):
    source_file_id: uuid.UUID
    name: str | None = Field(default=None, max_length=200)
    chain: list[dict]
    parent_chain_id: uuid.UUID | None = None


def chain_out(row: dict) -> dict:
    return {"id": str(row["id"]), "source_file_id": str(row["source_file_id"]), "project_id": str(row["project_id"]),
            "parent_chain_id": str(row["parent_chain_id"]) if row["parent_chain_id"] else None,
            "name": row["name"], "chain": row["chain"], "chain_hash": row["chain_hash"],
            "created_at": row["created_at"]}


@app.post("/v1/chains", status_code=201)
def save_chain(body: ChainIn, user: User = Depends(current_user)):
    f = owned_file(user, body.source_file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready.")
    try:
        chain = normalize_chain(body.chain)
    except ChainError as e:
        raise err(422, "invalid_chain", str(e))
    if body.parent_chain_id and not db.one(
            "select 1 from audiolab.processing_chains where id=%s and owner_id=%s", (body.parent_chain_id, user.id)):
        raise err(404, "not_found", "Parent chain not found")
    row = db.one(
        """insert into audiolab.processing_chains (owner_id, project_id, source_file_id, parent_chain_id, name, chain, chain_hash)
           values (%s, %s, %s, %s, %s, %s, %s) returning *""",
        (user.id, f["project_id"], f["id"], body.parent_chain_id, body.name, db.Jsonb(chain), chain_hash(chain)))
    return chain_out(row)


@app.get("/v1/chains/{chain_id}")
def get_chain(chain_id: uuid.UUID, user: User = Depends(current_user)):
    return chain_out(_owned_chain(user, chain_id))


def _owned_chain(user: User, chain_id) -> dict:
    row = db.one("select * from audiolab.processing_chains where id=%s and owner_id=%s", (chain_id, user.id))
    if not row:
        raise err(404, "not_found", "Chain not found")
    return row


class PreviewIn(BaseModel):
    start_seconds: float = Field(default=0.0, ge=0)
    duration_seconds: float = Field(default=30.0, gt=0, le=30)


@app.post("/v1/chains/{chain_id}/preview", status_code=202)
def preview_chain(chain_id: uuid.UUID, body: PreviewIn, user: User = Depends(current_user)):
    row = _owned_chain(user, chain_id)
    owned_file(user, row["source_file_id"])
    return job_out(_new_job(user, row["source_file_id"], "preview",
                            {"chain_id": str(row["id"]), "start_seconds": body.start_seconds,
                             "duration_seconds": body.duration_seconds}))


@app.post("/v1/chains/{chain_id}/render", status_code=202)
def render(chain_id: uuid.UUID, user: User = Depends(current_user)):
    row = _owned_chain(user, chain_id)
    owned_file(user, row["source_file_id"])
    _billing_check(user, "correct")
    return job_out(_new_job(user, row["source_file_id"], "render", {"chain_id": str(row["id"])}))


# ------------------------------------------------------------ mastering
class MasterIn(BaseModel):
    profile: str | None = Field(default=None, max_length=64)  # built-in slug or the id of a saved profile
    profile_name: str | None = Field(default=None, max_length=120)
    target_lufs: float
    ceiling_dbtp: float
    limiter_release_ms: float = 80.0
    chain: list[dict] = Field(default_factory=list)


class ProfileIn(BaseModel):
    name: str = Field(min_length=1, max_length=120)
    based_on: str | None = Field(default=None, max_length=64)
    target_lufs: float
    ceiling_dbtp: float
    limiter_release_ms: float = 80.0
    chain: list[dict] = Field(default_factory=list)


def _master_settings(body):
    try:
        return normalize_settings(body.target_lufs, body.ceiling_dbtp, body.chain, body.limiter_release_ms)
    except ChainError as e:
        raise err(422, "invalid_settings", str(e))


def profile_out(row: dict) -> dict:
    return {"id": str(row["id"]), "name": row["name"], "based_on": row["based_on"], "target_lufs": row["target_lufs"],
            "ceiling_dbtp": row["ceiling_dbtp"], "limiter_release_ms": row["limiter_release_ms"],
            "chain": row["chain"], "created_at": row["created_at"]}


@app.get("/v1/mastering/profiles")
def mastering_profiles(user: User = Depends(current_user)):
    rows = db.all_rows("select * from audiolab.mastering_profiles where owner_id = %s order by created_at desc", (user.id,))
    return {"builtin": profile_catalog(), "mine": [profile_out(r) for r in rows]}


@app.post("/v1/mastering/profiles", status_code=201)
def save_profile(body: ProfileIn, user: User = Depends(current_user)):
    s = _master_settings(body)
    if db.one("select count(*) as n from audiolab.mastering_profiles where owner_id = %s", (user.id,))["n"] >= 100:
        raise err(409, "too_many", "You can keep at most 100 profiles.")
    row = db.one(
        """insert into audiolab.mastering_profiles (owner_id, name, genre, based_on, target_lufs, ceiling_dbtp,
               limiter_release_ms, chain) values (%s, %s, %s, %s, %s, %s, %s, %s) returning *""",
        (user.id, body.name.strip(), PROFILES.get(body.based_on or "", {}).get("genre"), body.based_on,
         s.target_lufs, s.ceiling_dbtp, s.limiter_release_ms, db.Jsonb(s.chain)))
    return profile_out(row)


@app.delete("/v1/mastering/profiles/{profile_id}", status_code=204)
def delete_profile(profile_id: uuid.UUID, user: User = Depends(current_user)):
    row = db.one("delete from audiolab.mastering_profiles where id = %s and owner_id = %s returning id",
                 (profile_id, user.id))
    if not row:
        raise err(404, "not_found", "Profile not found")


@app.post("/v1/audio-files/{file_id}/master", status_code=202)
def start_master(file_id: uuid.UUID, body: MasterIn, user: User = Depends(current_user)):
    f = owned_file(user, file_id)
    if f["status"] != "ready":
        raise err(409, "not_ready", "The file is not ready.")
    if f["role"] not in ("original", "render", "master"):
        raise err(422, "not_masterable", "Exports cannot be mastered again; master the render or the original.")
    s = _master_settings(body)
    paid_by = _billing_check(user, "process")
    label = (body.profile_name or PROFILES.get(body.profile or "", {}).get("name") or "Custom").strip()[:120]
    # the stored chain records the whole master, final limiter included
    record = s.chain + [{"type": "limiter", "params": {"ceiling_dbtp": s.ceiling_dbtp,
                                                      "release_ms": s.limiter_release_ms,
                                                      "lookahead_ms": s.limiter_lookahead_ms}, "bypass": False}]
    row = db.one(
        """insert into audiolab.processing_chains (owner_id, project_id, source_file_id, name, chain, chain_hash)
           values (%s, %s, %s, %s, %s, %s) returning *""",
        (user.id, f["project_id"], f["id"], f"Master · {label} · {s.target_lufs:g} LUFS"[:200], db.Jsonb(record),
         settings_hash(s)))
    params = {"chain_id": str(row["id"]), "profile": body.profile, "profile_name": label,
              "target_lufs": s.target_lufs, "ceiling_dbtp": s.ceiling_dbtp,
              "limiter_release_ms": s.limiter_release_ms, "chain": s.chain}
    if paid_by == "credit":  # beyond the plan's allowance: spends one master credit
        params["credit"] = "1"
    return job_out(_new_job(user, f["id"], "master", params))


# ------------------------------------------------------------------ billing
def _billing_check(user: User, action: str, export_format: str | None = None, f: dict | None = None) -> str | None:
    try:
        return billing.check(user.id, action, export_format, f)
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)


class CheckoutIn(BaseModel):
    plan: str = Field(pattern="^(artist|professional|partner)$")
    interval: str = Field(pattern="^(month|year)$")
    member_code: str | None = Field(default=None, max_length=64)  # Souqsound clients: -20 %


@app.get("/v1/billing/plans")
def billing_plans():
    """Public: the offers shown on the home page."""
    return {"plans": billing.public_plans(), "currency": "EUR", "vat_included": True,
            "credit_packs": billing.public_credit_packs(),
            "souqsound_discount_pct": billing.SOUQSOUND_DISCOUNT_PCT, "payments_open": billing.configured()}


@app.get("/v1/billing/me")
def billing_me(user: User = Depends(current_user)):
    ensure_user(user)
    p = billing.user_plan(user.id)
    plan = billing.PLANS.get(p["plan"], billing.PLANS["free"])
    scope = plan.get("scope", "month")
    return {**p, "name": plan["name"], "limits": {"processing": plan["processing"], "exports": plan["exports"],
                                                  "scope": scope, "export_formats": plan["export_formats"],
                                                  "download_processed": plan["download_processed"],
                                                  "corrections": plan.get("corrections", True)},
            "usage": billing.usage(user.id, scope), "credits": billing.credits_balance(user.id), "enforced": billing.get_settings().billing_enforced,
            "payments_open": billing.configured()}


@app.post("/v1/billing/checkout", dependencies=[Depends(limit_user("checkout", 10))])
def billing_checkout(body: CheckoutIn, user: User = Depends(current_user)):
    ensure_user(user)
    try:
        return {"url": billing.checkout(user, body.plan, body.interval, body.member_code)}
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)


class CreditsIn(BaseModel):
    pack: str = Field(pattern="^(single|ep|album)$")


@app.post("/v1/billing/credits/checkout", dependencies=[Depends(limit_user("checkout", 10))])
def billing_credits_checkout(body: CreditsIn, user: User = Depends(current_user)):
    """Masters without a subscription: Stripe Checkout for a pack of master credits."""
    ensure_user(user)
    try:
        return {"url": billing.credits_checkout(user, body.pack)}
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)


@app.post("/v1/billing/portal", dependencies=[Depends(limit_user("checkout", 10))])
def billing_portal(user: User = Depends(current_user)):
    try:
        return {"url": billing.portal(user)}
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)


@app.post("/v1/billing/webhook")
async def billing_webhook(request: Request):
    payload = await request.body()
    try:
        billing.verify_signature(payload, request.headers.get("stripe-signature"),
                                 billing.get_settings().stripe_webhook_secret or "")
        result = billing.handle_event(json.loads(payload))
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)
    except ValueError:
        raise err(400, "bad_payload", "Invalid JSON.")
    return {"received": True, "result": result}


# --------------------------------------------------------- plugins (VST3 / AU)
class PluginCheckoutIn(BaseModel):
    product: str = Field(pattern="^(bundle|master|mix_doctor|room|vocal_styles|keys|beats|strings|chop|synth|pads)$")
    member_code: str | None = Field(default=None, max_length=64)  # Souqsound clients: -20 %


@app.get("/v1/plugins")
def plugins_catalog():
    """Public: the plugins, their lifetime prices and the plans that include them."""
    return plugins.catalog()


@app.get("/v1/plugins/me")
def plugins_me(user: User = Depends(current_user)):
    ensure_user(user)
    return {**plugins.entitlements(user.id),
            "downloads": plugins.downloads(user.id, storage, get_settings().plugin_version)}


@app.post("/v1/plugins/checkout", dependencies=[Depends(limit_user("checkout", 10))])
def plugins_checkout(body: PluginCheckoutIn, user: User = Depends(current_user)):
    ensure_user(user)
    try:
        return {"url": plugins.checkout(user, body.product, body.member_code)}
    except billing.BillingError as e:
        raise err(e.status, e.code, e.message)


# --------------------------------------------------------- plugin sign-in and licences
PLUGIN_ID = "^(master|mix_doctor|room|vocal_styles|keys|beats|strings|chop|synth|pads)$"


class PluginAuthStartIn(BaseModel):
    machine_id: str = Field(min_length=16, max_length=128, pattern="^[A-Za-z0-9_-]+$")
    machine_name: str = Field(min_length=1, max_length=120)
    plugin: str = Field(pattern=PLUGIN_ID)


class PluginAuthPollIn(BaseModel):
    device_code: str = Field(min_length=16, max_length=128)


class PluginAuthApproveIn(BaseModel):
    user_code: str = Field(min_length=8, max_length=16)


class PluginLicenseIn(BaseModel):
    license: str = Field(min_length=16, max_length=8192)


def _licensing(fn, *args):
    try:
        return fn(*args)
    except plugin_license.LicenseError as e:
        raise err(e.status, e.code, e.message, e.details)


@app.post("/v1/plugin-auth/start", dependencies=[Depends(limit_ip("plugin_start", 10))])
def plugin_auth_start(body: PluginAuthStartIn):
    """Called by a plugin: a code to approve on the site."""
    return _licensing(plugin_license.start, body.machine_id, body.machine_name, body.plugin, get_settings().app_url)


@app.post("/v1/plugin-auth/poll", dependencies=[Depends(limit_ip("plugin_poll", 60))])
def plugin_auth_poll(body: PluginAuthPollIn):
    """Called by a plugin until the user has approved its code: then returns the licence once."""
    return _licensing(plugin_license.poll, body.device_code)


@app.post("/v1/plugin-auth/refresh", dependencies=[Depends(limit_ip("plugin_licence", 30))])
def plugin_auth_refresh(body: PluginLicenseIn):
    """Called by a plugin with its licence: a fresh one, unless the computer was removed."""
    return _licensing(plugin_license.refresh, body.license)


@app.get("/v1/plugin-auth/public-key")
def plugin_auth_public_key():
    """The modulus the plugins are built with (plugins/common/license_public_key.txt)."""
    k = _licensing(plugin_license.key)
    return {"n": k["n"], "e": k["e"]}


@app.get("/v1/plugin-auth/codes/{user_code}", dependencies=[Depends(limit_user("plugin_code", 20))])
def plugin_auth_code(user_code: str, user: User = Depends(current_user)):
    ensure_user(user)
    return _licensing(plugin_license.describe, user.id, user_code)


@app.post("/v1/plugin-auth/approve", dependencies=[Depends(limit_user("plugin_code", 20))])
def plugin_auth_approve(body: PluginAuthApproveIn, user: User = Depends(current_user)):
    ensure_user(user)
    return _licensing(plugin_license.approve, user.id, body.user_code)


@app.get("/v1/plugin-auth/machines")
def plugin_machines(user: User = Depends(current_user)):
    ensure_user(user)
    return {"machines": plugin_license.machines(user.id), "max_activations": plugins.MAX_ACTIVATIONS}


@app.delete("/v1/plugin-auth/machines/{activation_id}", dependencies=[Depends(limit_user("machines", 10))])
def plugin_machine_remove(activation_id: uuid.UUID, user: User = Depends(current_user)):
    _licensing(plugin_license.remove_machine, user.id, activation_id)
    return {"machines": plugin_license.machines(user.id), "max_activations": plugins.MAX_ACTIVATIONS}


# --------------------------------------------------------- room calibration
ROOM_PROJECT = "Room measurements"


@functools.lru_cache(maxsize=1)
def _sweep_wav() -> bytes:
    out = io.BytesIO()
    sf.write(out, room_dsp.sweep_signal(), room_dsp.FS, subtype="PCM_24", format="WAV")
    return out.getvalue()


@app.get("/v1/room/sweep.wav")
def room_sweep():
    """The measurement file: a 20 Hz-20 kHz sweep on the left speaker, then on the right. Public, always the same."""
    return Response(_sweep_wav(), media_type="audio/wav", headers={
        "Content-Disposition": 'attachment; filename="souqsoundlab - sweep de mesure 48k.wav"',
        "Cache-Control": "public, max-age=86400"})


def _room_project(user: User) -> uuid.UUID:
    """Measurements live in a hidden (archived) project of their own, outside the user's song projects."""
    row = db.one("select id from audiolab.projects where owner_id = %s and name = %s and status = 'archived' "
                 "order by created_at limit 1", (user.id, ROOM_PROJECT))
    if row:
        return row["id"]
    return db.one("insert into audiolab.projects (owner_id, name, status, notes) values (%s, %s, 'archived', %s) "
                  "returning id", (user.id, ROOM_PROJECT, "Room calibration measurements"))["id"]


class RoomUploadIn(BaseModel):
    filename: str = Field(min_length=1, max_length=255)
    size_bytes: int = Field(gt=0)


@app.post("/v1/room/uploads", status_code=201, dependencies=[Depends(limit_user("uploads", 30))])
def room_upload(body: RoomUploadIn, user: User = Depends(current_user)):
    ensure_user(user)
    name = _upload_name(body.filename, body.size_bytes)
    return _register_upload(user, _room_project(user), "room_measurement", name, body.size_bytes)


def _room_summary(row: dict) -> dict:
    resp = row["response"] or {}
    chans = resp.get("channels", {})
    return {"id": str(row["id"]), "name": row["name"], "created_at": row["created_at"].isoformat(),
            "measurement_file_id": str(row["measurement_file_id"]) if row["measurement_file_id"] else None,
            "mode": resp.get("mode"), "channels": list(chans),
            "resonances": sum(len(c.get("resonances", [])) for c in chans.values()),
            "filters": sum(len(c.get("filters", [])) for c in chans.values()),
            "warnings": resp.get("warnings", [])}


@app.get("/v1/room/profiles")
def room_profiles(user: User = Depends(current_user)):
    rows = db.all_rows("select * from audiolab.room_profiles where owner_id = %s order by created_at desc", (user.id,))
    pending = db.all_rows(
        """select j.* from audiolab.processing_jobs j where j.owner_id = %s and j.kind = 'room_analysis'
           and (j.status in ('queued', 'running') or (j.status = 'failed' and j.created_at > now() - interval '1 day'))
           order by j.created_at desc limit 10""", (user.id,))
    return {"profiles": [_room_summary(r) for r in rows],
            "jobs": [{**job_out(j), "name": (j["params"] or {}).get("name")} for j in pending]}


def _owned_room(user: User, profile_id) -> dict:
    row = db.one("select * from audiolab.room_profiles where id = %s and owner_id = %s", (profile_id, user.id))
    if not row:
        raise err(404, "not_found", "Room profile not found")
    return row


@app.get("/v1/room/profiles/{profile_id}")
def room_profile(profile_id: uuid.UUID, user: User = Depends(current_user)):
    row = _owned_room(user, profile_id)
    return {**_room_summary(row), "response": row["response"], "correction": row["correction"]}


@app.get("/v1/room/profiles/{profile_id}/equalizer-apo.txt")
def room_profile_apo(profile_id: uuid.UUID, user: User = Depends(current_user)):
    row = _owned_room(user, profile_id)
    text = room_dsp.equalizer_apo((row["correction"] or {}).get("channels", {}))
    safe = re.sub(r"[^\w\- ]+", "", row["name"])[:80] or "room"
    return Response(text, media_type="text/plain; charset=utf-8", headers={
        "Content-Disposition": f'attachment; filename="souqsoundlab - {safe} - Equalizer APO.txt"'})


@app.post("/v1/plugin-room/correction", dependencies=[Depends(limit_ip("plugin_licence", 30))])
def plugin_room_correction(body: PluginLicenseIn):
    """Called by SouqSound Room with its licence: the account's latest room correction,
    as Equalizer APO text, so the plugin loads it in one click."""
    user_id = _licensing(plugin_license.account, body.license)
    row = db.one("""select name, correction from audiolab.room_profiles
                    where owner_id = %s and correction is not null order by created_at desc limit 1""", (user_id,))
    if not row or not (row["correction"] or {}).get("channels"):
        raise err(404, "no_room_profile",
                  "Aucune calibration sur ton compte : fais la mesure de ta pièce dans le Lab (Calibration de la pièce).")
    return {"name": row["name"], "text": room_dsp.equalizer_apo(row["correction"]["channels"])}


class RoomNameIn(BaseModel):
    name: str = Field(min_length=1, max_length=200)


@app.patch("/v1/room/profiles/{profile_id}")
def rename_room_profile(profile_id: uuid.UUID, body: RoomNameIn, user: User = Depends(current_user)):
    _owned_room(user, profile_id)
    db.execute("update audiolab.room_profiles set name = %s, updated_at = now() where id = %s",
               (body.name.strip(), profile_id))
    return room_profile(profile_id, user)


@app.delete("/v1/room/profiles/{profile_id}", status_code=204)
def delete_room_profile(profile_id: uuid.UUID, user: User = Depends(current_user)):
    row = db.one("delete from audiolab.room_profiles where id = %s and owner_id = %s returning id",
                 (profile_id, user.id))
    if not row:
        raise err(404, "not_found", "Room profile not found")


# ------------------------------------------- local storage (dev / self-host)
if isinstance(storage, LocalStorage):

    @app.put("/v1/storage/{key:path}")
    async def local_put(key: str, request: Request, exp: int, sig: str, max: int = 0):  # noqa: A002
        if not max or not storage.verify("PUT", key, exp, sig, max):
            raise err(403, "bad_signature", "Upload link is invalid or expired.")

        async def chunks():
            async for c in request.stream():
                yield c

        # collect asynchronously, write synchronously in bounded memory
        import tempfile

        total = 0
        with tempfile.SpooledTemporaryFile(max_size=8 << 20) as buf:
            async for c in chunks():
                total += len(c)
                if total > max:
                    raise err(413, "too_large", "Upload larger than declared size.")
                buf.write(c)
            buf.seek(0)
            try:
                storage.write_stream(key, iter(lambda: buf.read(1 << 20), b""), max)
            except StorageError as e:
                raise err(409, "storage", str(e))
        return {"stored_bytes": total}

    @app.get("/v1/storage/{key:path}")
    def local_get(key: str, exp: int, sig: str, dl: str | None = None):
        if not storage.verify("GET", key, exp, sig):
            raise err(403, "bad_signature", "Link is invalid or expired.")
        try:
            p = storage.path(key)
        except StorageError:
            raise err(404, "not_found", "Not found")
        if not p.is_file():
            raise err(404, "not_found", "Not found")
        if dl:
            name = re.sub(r'[\x00-\x1f\x7f"\\/]', "", PurePosixPath(dl).name)[:255] or "download"
            return FileResponse(p, filename=name, content_disposition_type="attachment")
        # stored files are only ever served as audio, data or a download, never as a page
        return FileResponse(p, headers={"Content-Security-Policy": "default-src 'none'; sandbox"})
