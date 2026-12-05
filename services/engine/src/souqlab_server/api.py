"""Audio Lab job API.

The API never runs DSP. It authenticates the user, hands out storage URLs,
validates uploads (size, checksum, real format via ffprobe), creates jobs and
reports their state. Analysis runs in the worker.
"""

from __future__ import annotations

import json
import uuid
from pathlib import PurePosixPath

from fastapi import Depends, FastAPI, HTTPException, Request
from fastapi.exceptions import RequestValidationError
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse
from pydantic import BaseModel, Field

import souqlab_dsp
from souqlab_dsp import UnsupportedAudioError, probe

from . import db
from .auth import User, current_user
from .config import get_settings
from .jobs import enqueue_analysis
from .storage import LocalStorage, StorageError, make_storage, sha256_of

ALLOWED_EXTENSIONS = {".wav", ".wave", ".aif", ".aiff", ".flac", ".mp3"}

settings = get_settings()
storage = make_storage(settings)
app = FastAPI(title="Souqsound Audio Lab API", version="0.1.0")
app.add_middleware(
    CORSMiddleware,
    allow_origins=settings.cors_origins,
    allow_methods=["GET", "POST", "PUT", "OPTIONS"],
    allow_headers=["Authorization", "Content-Type", "Range"],
    expose_headers=["Content-Range", "Accept-Ranges", "Content-Length"],
)


def err(status: int, code: str, message: str, details: dict | None = None):
    return HTTPException(status_code=status, detail={"code": code, "message": message, "details": details or {}})


@app.exception_handler(HTTPException)
async def http_error(_req: Request, exc: HTTPException):
    d = exc.detail if isinstance(exc.detail, dict) else {"code": "error", "message": str(exc.detail)}
    return JSONResponse(status_code=exc.status_code, content={"error": d})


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
    import subprocess

    ff = subprocess.run(["ffmpeg", "-version"], capture_output=True, text=True).stdout.split("\n")[0]
    db.one("select 1 as ok")
    return {"status": "ok", "dsp_version": souqlab_dsp.DSP_VERSION, "ffmpeg": ff, "storage": settings.storage_backend}


# ---------------------------------------------------------------- projects
class ProjectIn(BaseModel):
    name: str = Field(min_length=1, max_length=200)
    genre: str | None = Field(default=None, max_length=80)


@app.post("/v1/projects", status_code=201)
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


@app.post("/v1/projects/{project_id}/uploads", status_code=201)
def create_upload(project_id: uuid.UUID, body: UploadIn, user: User = Depends(current_user)):
    ensure_user(user)
    owned_project(user, project_id)
    name = PurePosixPath(body.filename.replace("\\", "/")).name
    ext = PurePosixPath(name).suffix.lower()
    if ext not in ALLOWED_EXTENSIONS:
        raise err(415, "unsupported_format", "Upload a WAV, AIFF, FLAC or MP3 file.")
    if body.size_bytes > settings.max_upload_bytes:
        raise err(413, "too_large", f"Files up to {settings.max_upload_bytes // (1024 ** 2)} MB are supported.")
    file_id = uuid.uuid4()
    key = f"u/{user.id}/p/{project_id}/originals/{file_id}{ext}"
    db.execute(
        """insert into audiolab.audio_files
           (id, owner_id, project_id, role, storage_key, original_filename, declared_size_bytes)
           values (%s, %s, %s, 'original', %s, %s, %s)""",
        (file_id, user.id, project_id, key, name, body.size_bytes),
    )
    return {"audio_file_id": str(file_id), "upload": storage.presign_put(key, body.size_bytes)}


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
    job = _new_analysis_job(user, file_id)
    return {"audio_file_id": str(file_id), "format": info.format, "sample_rate": info.sample_rate,
            "channels": info.channels, "bit_depth": info.bit_depth, "duration_seconds": info.duration_seconds,
            "job": job_out(job)}


def _new_analysis_job(user: User, file_id: uuid.UUID) -> dict:
    job = db.one(
        "insert into audiolab.processing_jobs (owner_id, audio_file_id, kind) values (%s, %s, 'analysis') returning *",
        (user.id, file_id),
    )
    try:
        enqueue_analysis(str(job["id"]))
    except Exception:
        db.execute(
            "update audiolab.processing_jobs set status='failed', error_code='queue_unavailable', "
            "error_message='The processing queue is not reachable.', finished_at=now() where id=%s",
            (job["id"],),
        )
        raise err(503, "queue_unavailable", "The processing queue is not reachable.")
    return job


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
    if row["status"] == "succeeded":
        rep = db.one("select id from audiolab.analysis_reports where job_id=%s", (job_id,))
        out["report_id"] = str(rep["id"]) if rep else None
    return out


@app.get("/v1/reports/{report_id}")
def get_report(report_id: uuid.UUID, user: User = Depends(current_user)):
    row = db.one("select * from audiolab.analysis_reports where id=%s and owner_id=%s", (report_id, user.id))
    if not row:
        raise err(404, "not_found", "Report not found")
    return {"id": str(row["id"]), "audio_file_id": str(row["audio_file_id"]), "created_at": row["created_at"],
            "report": row["report"]}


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
    def local_get(key: str, exp: int, sig: str):
        if not storage.verify("GET", key, exp, sig):
            raise err(403, "bad_signature", "Link is invalid or expired.")
        try:
            p = storage.path(key)
        except StorageError:
            raise err(404, "not_found", "Not found")
        if not p.is_file():
            raise err(404, "not_found", "Not found")
        return FileResponse(p)
