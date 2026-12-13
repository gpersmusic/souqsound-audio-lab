"""Security hardening: rate limits, job cap, webhook ordering, licence hand-out, headers."""
import time
import uuid

from souqlab_server import db, plugin_license

from test_billing import send, stripe  # noqa: F401  (fixture)


def test_plugin_sign_in_start_is_rate_limited_per_address(client_as, make_user):
    c = client_as(make_user())
    body = {"machine_id": uuid.uuid4().hex, "machine_name": "Studio", "plugin": "master"}
    codes = [c.post("/v1/plugin-auth/start", json=body).status_code for _ in range(12)]
    assert codes[:10] == [200] * 10
    assert codes[10] == 429
    r = c.post("/v1/plugin-auth/start", json=body)
    assert r.json()["error"]["code"] == "rate_limited" and int(r.headers["retry-after"]) > 0


def test_checkout_is_rate_limited_per_account(client_as, make_user):
    c = client_as(make_user())
    codes = [c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "month"}).status_code
             for _ in range(11)]
    assert 429 not in codes[:10] and codes[10] == 429


def test_active_jobs_are_capped_per_account(client_as, make_user):
    from souqlab_server import api

    user = make_user()
    c = client_as(user)
    pid = c.post("/v1/projects", json={"name": "cap"}).json()["id"]
    fid = c.post(f"/v1/projects/{pid}/uploads", json={"filename": "a.wav", "size_bytes": 10}).json()["audio_file_id"]
    for _ in range(api.MAX_ACTIVE_JOBS):
        db.execute("insert into audiolab.processing_jobs (owner_id, audio_file_id, kind) values (%s, %s, 'analysis')",
                   (user.id, fid))
    db.execute("update audiolab.audio_files set status = 'ready' where id = %s", (fid,))
    r = c.post(f"/v1/audio-files/{fid}/analyze")
    assert r.status_code == 429 and r.json()["error"]["code"] == "too_many_jobs"


def test_late_subscription_update_cannot_undo_a_cancellation(client_as, make_user, stripe):  # noqa: F811
    user = make_user()
    c = client_as(user)
    cus = f"cus_{uuid.uuid4().hex}"
    db.execute("update audiolab.users set stripe_customer_id=%s where id=%s", (cus, user.id))
    sub = {"id": f"sub_{uuid.uuid4().hex[:8]}", "customer": cus, "status": "active",
           "metadata": {"user_id": str(user.id), "plan": "partner", "interval": "month"},
           "items": {"data": [{"current_period_end": int(time.time()) + 30 * 86400}]}}
    stripe.subs[sub["id"]] = {**sub, "status": "canceled"}  # Stripe's current state
    send(c, {"id": f"evt_d_{uuid.uuid4().hex}", "type": "customer.subscription.deleted",
             "data": {"object": {**sub, "status": "canceled"}}})
    # an older "updated / active" event delivered late
    send(c, {"id": f"evt_u_{uuid.uuid4().hex}", "type": "customer.subscription.updated", "data": {"object": sub}})
    assert c.get("/v1/billing/me").json()["plan"] == "free"


def test_licence_is_handed_out_once(client_as, make_user, monkeypatch):
    user = make_user()
    monkeypatch.setattr(plugin_license.plugins, "entitlements",
                        lambda uid: {"plan": "owner", "access": {"master": "subscription"}})
    c = client_as(user)
    start = c.post("/v1/plugin-auth/start", json={"machine_id": uuid.uuid4().hex, "machine_name": "PC",
                                                  "plugin": "master"}).json()
    assert c.post("/v1/plugin-auth/approve", json={"user_code": start["user_code"]}).status_code == 200
    first = c.post("/v1/plugin-auth/poll", json={"device_code": start["device_code"]})
    assert first.json()["status"] == "approved" and first.json()["license"]
    assert c.post("/v1/plugin-auth/poll", json={"device_code": start["device_code"]}).status_code == 404


def test_computer_removals_are_limited(client_as, make_user):
    user = make_user()
    c = client_as(user)
    ids = []
    for i in range(plugin_license.MAX_REMOVALS_PER_MONTH + 1):
        ids.append(db.one("insert into audiolab.plugin_activations (user_id, machine_id, machine_name) "
                          "values (%s, %s, %s) returning id", (user.id, f"m{i}{uuid.uuid4().hex}", f"PC {i}"))["id"])
    for i in range(plugin_license.MAX_REMOVALS_PER_MONTH):
        assert c.delete(f"/v1/plugin-auth/machines/{ids[i]}").status_code == 200
    r = c.delete(f"/v1/plugin-auth/machines/{ids[-1]}")
    assert r.status_code == 429 and r.json()["error"]["code"] == "too_many_removals"


def test_health_reveals_nothing_and_headers_are_set(client_as, make_user):
    c = client_as(make_user())
    r = c.get("/v1/health")
    assert r.json() == {"status": "ok"}
    r = c.get("/v1/billing/me")
    assert r.headers["x-content-type-options"] == "nosniff" and r.headers["cache-control"] == "no-store"
