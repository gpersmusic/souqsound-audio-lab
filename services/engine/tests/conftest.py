"""Backend tests run against a real Postgres (Supabase stub + the real
migration) and a real Redis. scripts/test-backend.sh provides both."""

import os
import uuid

import pytest

if not os.environ.get("DATABASE_URL"):
    pytest.skip("DATABASE_URL not set; run scripts/test-backend.sh", allow_module_level=True)


@pytest.fixture
def make_user():
    from souqlab_server import db

    def _make():
        uid = str(uuid.uuid4())
        db.execute("insert into auth.users (id, email) values (%s, %s)", (uid, f"{uid[:8]}@example.test"))
        from souqlab_server.auth import User

        return User(id=uid, email=None)

    return _make


@pytest.fixture
def client_as():
    from fastapi.testclient import TestClient

    from souqlab_server.api import app
    from souqlab_server.auth import current_user

    def _client(user):
        app.dependency_overrides[current_user] = lambda: user
        return TestClient(app)

    yield _client
    app.dependency_overrides.clear()


@pytest.fixture(autouse=True)
def _fresh_rate_limits():
    """Each test starts with empty rate-limit counters (they live in Redis)."""
    from souqlab_server import ratelimit

    def clear():
        r = ratelimit._redis()
        for k in r.scan_iter("rl:*"):
            r.delete(k)
    clear()
    yield
    clear()


@pytest.fixture(scope="session", autouse=True)
def _close_pool():
    yield
    from souqlab_server import db

    db.pool().close()
