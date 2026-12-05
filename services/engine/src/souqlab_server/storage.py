"""Object storage.

`LocalStorage` keeps files on disk and hands out HMAC-signed, expiring URLs
served by the API itself. It is what the local/dev setup uses.
`S3Storage` targets any S3-compatible service (Backblaze B2's S3 API) with
real presigned URLs. Originals are written once and never overwritten.
"""

from __future__ import annotations

import hashlib
import hmac
import os
import time
from contextlib import contextmanager
from pathlib import Path
from tempfile import NamedTemporaryFile
from urllib.parse import quote, urlencode

from .config import Settings

URL_TTL_SECONDS = 3600


class StorageError(Exception):
    pass


def _safe_key(key: str) -> str:
    parts = key.split("/")
    if not key or key.startswith("/") or any(p in ("", ".", "..") for p in parts):
        raise StorageError("invalid key")
    return key


class LocalStorage:
    def __init__(self, settings: Settings):
        self.root = Path(settings.local_storage_dir).resolve()
        self.root.mkdir(parents=True, exist_ok=True)
        self.secret = settings.signing_secret.encode()
        self.base = settings.public_api_url

    def path(self, key: str) -> Path:
        p = (self.root / _safe_key(key)).resolve()
        if self.root not in p.parents:
            raise StorageError("invalid key")
        return p

    def sign(self, method: str, key: str, expires: int, max_bytes: int = 0) -> str:
        msg = f"{method}\n{key}\n{expires}\n{max_bytes}".encode()
        return hmac.new(self.secret, msg, hashlib.sha256).hexdigest()

    def verify(self, method: str, key: str, expires: int, sig: str, max_bytes: int = 0) -> bool:
        if expires < time.time():
            return False
        return hmac.compare_digest(self.sign(method, key, expires, max_bytes), sig)

    def _url(self, method: str, key: str, max_bytes: int = 0) -> str:
        exp = int(time.time()) + URL_TTL_SECONDS
        q = {"exp": exp, "sig": self.sign(method, key, exp, max_bytes)}
        if max_bytes:
            q["max"] = max_bytes
        return f"{self.base}/v1/storage/{quote(key)}?{urlencode(q)}"

    def presign_put(self, key: str, size_bytes: int, content_type: str | None = None) -> dict:
        return {"url": self._url("PUT", key, size_bytes), "method": "PUT", "headers": {}}

    def presign_get(self, key: str, download_name: str | None = None) -> str:
        url = self._url("GET", key)
        return f"{url}&{urlencode({'dl': download_name})}" if download_name else url

    def exists(self, key: str) -> bool:
        return self.path(key).is_file()

    def write_stream(self, key: str, chunks, max_bytes: int) -> int:
        dest = self.path(key)
        if dest.exists():
            raise StorageError("object already exists")
        dest.parent.mkdir(parents=True, exist_ok=True)
        total = 0
        with NamedTemporaryFile(dir=dest.parent, delete=False) as tmp:
            try:
                for chunk in chunks:
                    total += len(chunk)
                    if total > max_bytes:
                        raise StorageError("upload larger than declared size")
                    tmp.write(chunk)
                tmp.flush()
                os.fsync(tmp.fileno())
            except BaseException:
                os.unlink(tmp.name)
                raise
        os.link(tmp.name, dest)  # fails if dest appeared meanwhile: originals are write-once
        os.unlink(tmp.name)
        return total

    def put_bytes(self, key: str, data: bytes) -> None:
        dest = self.path(key)
        dest.parent.mkdir(parents=True, exist_ok=True)
        tmp = dest.with_suffix(dest.suffix + ".tmp")
        tmp.write_bytes(data)
        tmp.replace(dest)

    def get_bytes(self, key: str) -> bytes:
        return self.path(key).read_bytes()

    @contextmanager
    def local_copy(self, key: str):
        yield self.path(key)


class S3Storage:  # pragma: no cover - needs real credentials; see README
    def __init__(self, settings: Settings):
        import boto3

        self.bucket = settings.s3_bucket
        self.client = boto3.client(
            "s3",
            endpoint_url=settings.s3_endpoint_url,
            region_name=settings.s3_region,
            aws_access_key_id=settings.s3_access_key_id,
            aws_secret_access_key=settings.s3_secret_access_key,
        )

    def presign_put(self, key: str, size_bytes: int, content_type: str | None = None) -> dict:
        params = {"Bucket": self.bucket, "Key": _safe_key(key), "ContentLength": size_bytes}
        url = self.client.generate_presigned_url("put_object", Params=params, ExpiresIn=URL_TTL_SECONDS)
        return {"url": url, "method": "PUT", "headers": {}}

    def presign_get(self, key: str, download_name: str | None = None) -> str:
        params = {"Bucket": self.bucket, "Key": _safe_key(key)}
        if download_name:
            safe = download_name.replace('"', "")
            params["ResponseContentDisposition"] = f'attachment; filename="{safe}"'
        return self.client.generate_presigned_url("get_object", Params=params, ExpiresIn=URL_TTL_SECONDS)

    def exists(self, key: str) -> bool:
        try:
            self.client.head_object(Bucket=self.bucket, Key=key)
            return True
        except Exception:
            return False

    def put_bytes(self, key: str, data: bytes) -> None:
        self.client.put_object(Bucket=self.bucket, Key=_safe_key(key), Body=data)

    def get_bytes(self, key: str) -> bytes:
        return self.client.get_object(Bucket=self.bucket, Key=key)["Body"].read()

    @contextmanager
    def local_copy(self, key: str):
        with NamedTemporaryFile(suffix=Path(key).suffix) as tmp:
            self.client.download_fileobj(self.bucket, key, tmp)
            tmp.flush()
            yield Path(tmp.name)


def make_storage(settings: Settings):
    if settings.storage_backend == "local":
        return LocalStorage(settings)
    if settings.storage_backend == "s3":
        return S3Storage(settings)
    raise RuntimeError(f"Unknown STORAGE_BACKEND {settings.storage_backend!r}")


def sha256_of(path: Path) -> tuple[str, int]:
    h = hashlib.sha256()
    n = 0
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            h.update(chunk)
            n += len(chunk)
    return h.hexdigest(), n


__all__ = ["LocalStorage", "S3Storage", "StorageError", "make_storage", "sha256_of"]
