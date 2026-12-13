"""Rate limits, counted in Redis (shared by every API process).

A fixed one-minute window per key: `limit_ip("name", 10)` allows 10 calls a minute from
one address, `limit_user("name", 10)` 10 calls a minute per signed-in account. When Redis
cannot be reached the call is let through: a limiter outage must not take the site down.

The client address is the one uvicorn reads from X-Forwarded-For, which Caddy sets
itself (Caddy ignores the header sent by the browser), so it cannot be forged.
"""
from __future__ import annotations

import logging
import os
import time
from functools import lru_cache

from fastapi import Depends, HTTPException, Request
from redis import Redis

from .auth import User, current_user
from .config import get_settings

log = logging.getLogger(__name__)
WINDOW_SECONDS = 60


def enabled() -> bool:
    return (os.environ.get("RATE_LIMITS", "on") or "on").lower() not in ("0", "off", "false", "no")


@lru_cache
def _redis() -> Redis:
    return Redis.from_url(get_settings().redis_url, socket_timeout=0.5, socket_connect_timeout=0.5)


def hit(bucket: str, key: str, limit: int, window: int = WINDOW_SECONDS) -> None:
    """Counts one call; raises 429 once `limit` calls were made in the current window."""
    if not enabled():
        return
    slot = int(time.time() // window)
    name = f"rl:{bucket}:{key}:{slot}"
    try:
        pipe = _redis().pipeline()
        pipe.incr(name)
        pipe.expire(name, window + 5)
        count = pipe.execute()[0]
    except Exception:  # Redis down: fail open
        log.warning("rate limiter unavailable", exc_info=True)
        return
    if count > limit:
        retry = window - int(time.time()) % window
        raise HTTPException(
            status_code=429,
            detail={"code": "rate_limited", "message": "Trop de requêtes. Réessaie dans un instant.",
                    "details": {"retry_after": retry}},
            headers={"Retry-After": str(retry)},
        )


def client_ip(request: Request) -> str:
    return request.client.host if request.client else "unknown"


def limit_ip(bucket: str, per_minute: int):
    def dep(request: Request) -> None:
        hit(bucket, client_ip(request), per_minute)
    return dep


def limit_user(bucket: str, per_minute: int):
    def dep(user: User = Depends(current_user)) -> None:
        hit(bucket, user.id, per_minute)
    return dep


__all__ = ["client_ip", "enabled", "hit", "limit_ip", "limit_user"]
