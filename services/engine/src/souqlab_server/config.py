from __future__ import annotations

import os
from dataclasses import dataclass, field
from functools import lru_cache


def _env(name: str, default: str | None = None, required: bool = False) -> str | None:
    v = os.environ.get(name, default)
    if required and not v:
        raise RuntimeError(f"Environment variable {name} is required")
    return v


@dataclass(frozen=True)
class Settings:
    database_url: str
    redis_url: str
    supabase_url: str
    supabase_anon_key: str
    public_api_url: str
    signing_secret: str
    storage_backend: str  # "local" or "s3"
    local_storage_dir: str
    s3_endpoint_url: str | None
    s3_bucket: str | None
    s3_region: str | None
    s3_access_key_id: str | None
    s3_secret_access_key: str | None
    max_upload_bytes: int
    max_duration_seconds: float
    cors_origins: list[str] = field(default_factory=list)
    queue_name: str = "analysis"
    app_url: str = "http://localhost:3000"
    stripe_secret_key: str | None = None
    stripe_webhook_secret: str | None = None
    vat_france: bool = False  # 20 % VAT (included in prices) for buyers in France only
    member_codes: str | None = None  # comma-separated Souqsound member codes
    # Per-client codes (SQS-XXXX-XXXX) are checked against Souqsound itself:
    # POST {souqsound_verify_url} with "Authorization: Bearer {souqsound_verify_secret}".
    souqsound_verify_url: str | None = None
    souqsound_verify_secret: str | None = None
    billing_enforced: bool = False  # plan limits apply only once this is on
    plugin_version: str | None = None  # installers in storage under plugins/releases/<version>/


@lru_cache
def get_settings() -> Settings:
    backend = _env("STORAGE_BACKEND", "local")
    return Settings(
        database_url=_env("DATABASE_URL", required=True),
        redis_url=_env("REDIS_URL", "redis://localhost:6379/0"),
        supabase_url=(_env("SUPABASE_URL", "") or "").rstrip("/"),
        supabase_anon_key=_env("SUPABASE_ANON_KEY", "") or "",
        public_api_url=(_env("PUBLIC_API_URL", "http://localhost:8000") or "").rstrip("/"),
        signing_secret=_env("SIGNING_SECRET", required=True),
        storage_backend=backend,
        local_storage_dir=_env("LOCAL_STORAGE_DIR", "./data/storage"),
        s3_endpoint_url=_env("S3_ENDPOINT_URL"),
        s3_bucket=_env("S3_BUCKET"),
        s3_region=_env("S3_REGION"),
        s3_access_key_id=_env("S3_ACCESS_KEY_ID"),
        s3_secret_access_key=_env("S3_SECRET_ACCESS_KEY"),
        max_upload_bytes=int(_env("MAX_UPLOAD_BYTES", str(1024**3))),
        max_duration_seconds=float(_env("MAX_DURATION_SECONDS", str(30 * 60))),
        cors_origins=[o.strip() for o in (_env("CORS_ORIGINS", "http://localhost:3000") or "").split(",") if o.strip()],
        app_url=(_env("APP_URL", "") or _env("PUBLIC_API_URL", "http://localhost:3000") or "").rstrip("/"),
        stripe_secret_key=_env("STRIPE_SECRET_KEY") or None,
        stripe_webhook_secret=_env("STRIPE_WEBHOOK_SECRET") or None,
        vat_france=(_env("VAT_FRANCE", "") or "").lower() in ("1", "true", "yes"),
        member_codes=_env("SOUQSOUND_MEMBER_CODES") or None,
        souqsound_verify_url=_env("SOUQSOUND_VERIFY_URL") or None,
        souqsound_verify_secret=_env("SOUQSOUND_VERIFY_SECRET") or None,
        billing_enforced=(_env("BILLING_ENFORCED", "") or "").lower() in ("1", "true", "yes"),
        plugin_version=_env("PLUGIN_VERSION") or None,
    )
