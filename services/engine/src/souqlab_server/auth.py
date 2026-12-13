"""Supabase access-token verification.

The token is checked by asking Supabase Auth itself (GET /auth/v1/user), which
works for both legacy HS256 and asymmetric signing keys and honours sign-out.
Results are cached for 60 seconds per token.
"""

from __future__ import annotations

import hashlib
import time
from dataclasses import dataclass

import httpx
from fastapi import Header, HTTPException

from .config import get_settings

_CACHE: dict[str, tuple[float, "User"]] = {}
CACHE_SECONDS = 60
CACHE_MAX = 5000  # tokens kept at most; the cache is cleared beyond (bounded memory)


@dataclass(frozen=True)
class User:
    id: str
    email: str | None


def _unauthorized(msg="Sign in required"):
    return HTTPException(status_code=401, detail={"code": "unauthorized", "message": msg})


def current_user(authorization: str | None = Header(default=None)) -> User:
    if not authorization or not authorization.lower().startswith("bearer "):
        raise _unauthorized()
    token = authorization.split(" ", 1)[1].strip()
    key = hashlib.sha256(token.encode()).hexdigest()
    hit = _CACHE.get(key)
    if hit and hit[0] > time.time():
        return hit[1]
    s = get_settings()
    if not s.supabase_url or not s.supabase_anon_key:
        raise HTTPException(status_code=500, detail={"code": "config", "message": "Supabase is not configured"})
    try:
        r = httpx.get(
            f"{s.supabase_url}/auth/v1/user",
            headers={"Authorization": f"Bearer {token}", "apikey": s.supabase_anon_key},
            timeout=10,
        )
    except httpx.HTTPError:
        raise HTTPException(status_code=503, detail={"code": "auth_unreachable", "message": "Could not reach Supabase Auth"})
    if r.status_code != 200:
        raise _unauthorized("Session expired or invalid")
    data = r.json()
    user = User(id=data["id"], email=data.get("email"))
    if len(_CACHE) >= CACHE_MAX:
        now = time.time()
        for k in [k for k, v in _CACHE.items() if v[0] <= now]:
            _CACHE.pop(k, None)
        if len(_CACHE) >= CACHE_MAX:
            _CACHE.clear()
    _CACHE[key] = (time.time() + CACHE_SECONDS, user)
    return user
