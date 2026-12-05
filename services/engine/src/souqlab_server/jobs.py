"""Queue glue. Postgres is the source of truth for job state; Redis only
carries the job id to a worker."""

from __future__ import annotations

from functools import lru_cache

from redis import Redis
from rq import Queue

from .config import get_settings

JOB_TIMEOUT_SECONDS = 60 * 60


@lru_cache
def queue() -> Queue:
    s = get_settings()
    return Queue(s.queue_name, connection=Redis.from_url(s.redis_url))


def enqueue_analysis(job_id: str) -> None:
    queue().enqueue(
        "souqlab_server.worker.run_analysis",
        job_id,
        job_id=f"analysis-{job_id}",
        job_timeout=JOB_TIMEOUT_SECONDS,
        result_ttl=3600,
        failure_ttl=7 * 24 * 3600,
    )
