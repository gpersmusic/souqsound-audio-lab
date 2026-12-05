"""Postgres access for the backend (service connection, bypasses RLS).

Every query that acts on behalf of a user filters by that user's id
explicitly, so ownership is enforced here as well as by RLS for browser reads.
"""

from __future__ import annotations

from contextlib import contextmanager
from functools import lru_cache

from psycopg.rows import dict_row
from psycopg.types.json import Jsonb
from psycopg_pool import ConnectionPool

from .config import get_settings


@lru_cache
def pool() -> ConnectionPool:
    return ConnectionPool(
        get_settings().database_url,
        min_size=1,
        max_size=10,
        kwargs={"row_factory": dict_row, "autocommit": True, "prepare_threshold": None},
        open=True,
    )


@contextmanager
def conn():
    with pool().connection() as c:
        yield c


def one(sql: str, params: tuple | dict = ()) -> dict | None:
    with conn() as c:
        return c.execute(sql, params).fetchone()


def all_rows(sql: str, params: tuple | dict = ()) -> list[dict]:
    with conn() as c:
        return c.execute(sql, params).fetchall()


def execute(sql: str, params: tuple | dict = ()) -> None:
    with conn() as c:
        c.execute(sql, params)


__all__ = ["Jsonb", "all_rows", "conn", "execute", "one", "pool"]
