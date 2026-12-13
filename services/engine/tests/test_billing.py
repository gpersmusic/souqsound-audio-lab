"""Subscriptions: checkout, signed webhooks, plan limits. Stripe itself is replaced by a fake."""
import uuid

import dataclasses
import hashlib
import hmac
import json
import time

import pytest

from souqlab_server import billing, db
from souqlab_server.config import get_settings

from test_end_to_end import run_worker
from test_mix_doctor import analysed_file, muddy_mix_bytes

SECRET = "whsec_test"


RUN = uuid.uuid4().hex[:12]  # the test database persists between runs


@pytest.fixture
def stripe(monkeypatch):
    """Billing configured with a fake Stripe that records calls."""
    cfg = dataclasses.replace(get_settings(), stripe_secret_key="sk_test_x", stripe_webhook_secret=SECRET,
                              member_codes="SOUQ2026, other", app_url="https://lab.example")
    monkeypatch.setattr(billing, "get_settings", lambda: cfg)
    calls = []
    subs = {}

    def fake(method, path, data=None):
        calls.append((method, path, data))
        if path == "/customers":
            return {"id": f"cus_{uuid.uuid4().hex}"}
        if path == "/checkout/sessions":
            return {"id": "cs_1", "url": "https://checkout.stripe.com/c/pay/cs_1"}
        if path == "/billing_portal/sessions":
            return {"url": "https://billing.stripe.com/p/session/1"}
        if path.startswith("/tax_rates"):
            return {"data": []} if method == "GET" else {"id": "txr_fr"}
        if path.startswith("/subscriptions/"):
            return subs[path.rsplit("/", 1)[1]]
        raise AssertionError(path)

    monkeypatch.setattr(billing, "_stripe", fake)

    class S:
        pass
    s = S()
    s.calls, s.subs, s.cfg = calls, subs, cfg
    s.enforce = lambda: monkeypatch.setattr(billing, "get_settings", lambda: dataclasses.replace(cfg, billing_enforced=True))
    return s


def send(c, event, secret=SECRET, t=None):
    body = json.dumps(event).encode()
    t = int(time.time()) if t is None else t
    sig = hmac.new(secret.encode(), f"{t}.".encode() + body, hashlib.sha256).hexdigest()
    return c.post("/v1/billing/webhook", content=body, headers={"stripe-signature": f"t={t},v1={sig}",
                                                                 "content-type": "application/json"})


def sub_event(eid, typ, sub):
    return {"id": eid, "type": typ, "data": {"object": sub}}


def test_plans_are_public(client_as, make_user):
    c = client_as(make_user())
    r = c.get("/v1/billing/plans").json()
    ids = {p["id"]: p for p in r["plans"]}
    assert list(ids) == ["free", "artist", "professional", "partner"]  # earlier offers are no longer sold
    assert (ids["artist"]["month_cents"], ids["artist"]["year_cents"]) == (1500, 10800)
    assert (ids["professional"]["month_cents"], ids["professional"]["year_cents"]) == (3500, 25200)
    assert (ids["partner"]["month_cents"], ids["partner"]["year_cents"]) == (9900, 94800)
    assert ids["artist"]["souqsound_month_cents"] == 1200 and ids["partner"]["souqsound_year_cents"] == 75840
    assert ids["professional"]["trial_days"] == 7 and ids["artist"]["trial_days"] == 0
    assert ids["free"]["processing"] == 1 and ids["free"]["scope"] == "total"
    assert ids["free"]["export_formats"] == ["mp3_320"] and not ids["artist"]["corrections"]
    assert r["souqsound_discount_pct"] == 20 and r["vat_included"] and r["payments_open"] is False  # no Stripe key in the test environment


def test_checkout_then_webhook_activates_the_plan(client_as, make_user, stripe):
    user = make_user()
    c = client_as(user)
    assert c.post("/v1/billing/checkout", json={"plan": "member", "interval": "year"}).status_code == 422  # not sold
    assert c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "year",
                                                "member_code": "nope"}).status_code == 403
    r = c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "month"})
    assert r.status_code == 200 and stripe.calls[-1][2]["line_items[0][price_data][unit_amount]"] == "1500"
    assert stripe.calls[-1][2]["allow_promotion_codes"] == "true"  # seasonal codes
    assert "subscription_data[trial_period_days]" not in stripe.calls[-1][2]  # no trial on Artist
    # a Souqsound client pays 20 % less
    r = c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "year", "member_code": " souq2026 "})
    assert r.status_code == 200 and r.json()["url"].startswith("https://checkout.stripe.com/")
    data = stripe.calls[-1][2]
    assert data["line_items[0][price_data][unit_amount]"] == "8640"
    assert data["allow_promotion_codes"] == "false"  # never stacked with the client discount
    assert data["line_items[0][price_data][recurring][interval]"] == "year"
    assert data["subscription_data[metadata][plan]"] == "artist"
    assert data["subscription_data[metadata][souqsound_client]"] == "1"
    assert data["success_url"] == "https://lab.example/settings?billing=success"
    # complete invoices: billing address + optional VAT number, no VAT line unless a rate is set
    assert data["billing_address_collection"] == "required" and data["tax_id_collection[enabled]"] == "true"
    assert "line_items[0][dynamic_tax_rates][0]" not in data
    # coming back from Checkout changes nothing: only the signed webhook does
    me = c.get("/v1/billing/me").json()
    assert me["plan"] == "free"
    cus = db.one("select stripe_customer_id from audiolab.users where id=%s", (user.id,))["stripe_customer_id"]
    sub = {"id": "sub_1", "customer": cus, "status": "active", "metadata": {"user_id": str(user.id), "plan": "artist",
           "interval": "year"}, "items": {"data": [{"current_period_end": int(time.time()) + 365 * 86400}]}}
    stripe.subs["sub_1"] = sub
    ev = {"id": f"evt_1_{RUN}", "type": "checkout.session.completed",
          "data": {"object": {"mode": "subscription", "customer": cus, "subscription": "sub_1",
                              "client_reference_id": str(user.id), "metadata": {"user_id": str(user.id)}}}}
    assert send(c, ev).json()["result"] == "applied"
    assert send(c, ev).json()["result"] == "duplicate"
    me = c.get("/v1/billing/me").json()
    assert me["plan"] == "artist" and me["interval"] == "year" and me["status"] == "active"
    assert me["current_period_end"] is not None
    # already subscribed: changes go through the portal
    assert c.post("/v1/billing/checkout", json={"plan": "partner", "interval": "month"}).status_code == 409
    assert c.post("/v1/billing/portal").json()["url"].startswith("https://billing.stripe.com/")
    # cancellation brings the account back to free
    assert send(c, sub_event(f"evt_2_{RUN}", "customer.subscription.deleted", {**sub, "status": "canceled"})).status_code == 200
    assert c.get("/v1/billing/me").json()["plan"] == "free"


def test_webhook_signature_is_required(client_as, make_user, stripe):
    c = client_as(make_user())
    ev = sub_event(f"evt_x_{RUN}", "customer.subscription.updated", {"id": "sub_x", "status": "active"})
    assert send(c, ev, secret="wrong").status_code == 400
    assert send(c, ev, t=int(time.time()) - 3600).status_code == 400
    assert c.post("/v1/billing/webhook", content=b"{}").status_code == 400
    assert db.one("select count(*) as n from audiolab.billing_events where id='evt_x'")["n"] == 0


def test_users_cannot_set_their_own_plan():
    grants = db.all_rows("select privilege_type, column_name from information_schema.column_privileges "
                         "where table_schema='audiolab' and table_name='users' and grantee='authenticated' "
                         "and privilege_type='UPDATE'")
    assert {g["column_name"] for g in grants} == {"display_name"}


def test_limits_apply_only_when_enforced(client_as, make_user, stripe):
    c = client_as(make_user())
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    assert c.post(f"/v1/audio-files/{fid}/exports", json={"format": "wav24"}).status_code == 202  # not enforced
    run_worker()
    stripe.enforce()
    # Discovery: MP3 only
    r = c.post(f"/v1/audio-files/{fid}/exports", json={"format": "wav24"})
    assert r.status_code == 402 and r.json()["error"]["code"] == "plan_format"
    assert c.post(f"/v1/audio-files/{fid}/exports", json={"format": "mp3_320"}).status_code == 202
    run_worker()
    # Discovery: one mix in total, and it cannot be downloaded outside an MP3 export
    ch = c.post("/v1/chains", json={"source_file_id": fid, "chain": []}).json()
    assert c.post(f"/v1/chains/{ch['id']}/render").status_code == 202
    run_worker()
    r = c.post(f"/v1/chains/{ch['id']}/render")
    assert r.status_code == 402 and r.json()["error"]["code"] == "limit_reached"
    me = c.get("/v1/billing/me").json()
    assert me["enforced"] and me["limits"]["scope"] == "total" and me["usage"]["processing"] == 1
    rid = db.one("select id from audiolab.audio_files where parent_file_id=%s and role='render'", (fid,))["id"]
    r = c.get(f"/v1/audio-files/{rid}/download")
    assert r.status_code == 402 and r.json()["error"]["code"] == "plan_download"
    assert c.get(f"/v1/audio-files/{fid}/download").status_code == 200  # the user's own upload is always theirs


def test_artist_masters_without_limit_but_no_corrections(make_user, stripe):
    user = make_user()
    db.execute("update audiolab.users set plan = 'artist', plan_status = 'active' where id = %s", (user.id,))
    stripe.enforce()
    for _ in range(3):
        billing.check(user.id, "process")
    billing.check(user.id, "export", "wav16")
    with pytest.raises(billing.BillingError) as e:
        billing.check(user.id, "export", "wav24")
    assert e.value.code == "plan_format"
    with pytest.raises(billing.BillingError) as e:
        billing.check(user.id, "correct")
    assert e.value.code == "plan_corrections"
    db.execute("update audiolab.users set plan = 'professional' where id = %s", (user.id,))
    billing.check(user.id, "correct")
    billing.check(user.id, "export", "wav24")


def test_owner_has_every_right_and_is_never_billed(client_as, make_user, stripe, monkeypatch):
    owner = make_user()
    db.execute("update audiolab.users set plan = 'owner' where id = %s", (owner.id,))
    cfg = dataclasses.replace(billing.get_settings(), billing_enforced=True)
    monkeypatch.setattr(billing, "get_settings", lambda: cfg)
    # no limit applies, whatever the usage or the format
    for _ in range(3):
        billing.check(owner.id, "process")
    billing.check(owner.id, "export", "wav_24")
    billing.check(owner.id, "download_processed")
    c = client_as(owner)
    me = c.get("/v1/billing/me").json()
    assert me["plan"] == "owner" and me["limits"]["processing"] is None
    # the owner plan is not on sale and cannot be replaced by a checkout or a webhook
    assert "owner" not in [p["id"] for p in c.get("/v1/billing/plans").json()["plans"]]
    r = c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "month"})
    assert r.status_code == 409 and r.json()["error"]["code"] == "owner_account"
    sub = {"id": f"sub_{RUN}_o", "customer": None, "status": "canceled", "metadata": {"user_id": str(owner.id)}}
    assert send(c, sub_event(f"evt_o_{RUN}", "customer.subscription.deleted", sub)).status_code == 200
    assert billing.user_plan(owner.id)["plan"] == "owner"


def test_vat_france_applies_a_dynamic_fr_rate(client_as, make_user, stripe, monkeypatch):
    cfg = dataclasses.replace(stripe.cfg, vat_france=True)
    monkeypatch.setattr(billing, "get_settings", lambda: cfg)
    billing._VAT_FR.clear()
    c = client_as(make_user())
    assert c.post("/v1/billing/checkout", json={"plan": "artist", "interval": "month"}).status_code == 200
    assert stripe.calls[-1][2]["line_items[0][dynamic_tax_rates][0]"] == "txr_fr"
    created = [d for m, p, d in stripe.calls if m == "POST" and p == "/tax_rates"]
    assert len(created) == 1 and created[0]["country"] == "FR" and created[0]["inclusive"] == "true"


def test_professional_trial_is_granted_once(client_as, make_user, stripe):
    user = make_user()
    c = client_as(user)
    assert c.post("/v1/billing/checkout", json={"plan": "professional", "interval": "month"}).status_code == 200
    data = stripe.calls[-1][2]
    assert data["line_items[0][price_data][unit_amount]"] == "3500"
    assert data["subscription_data[trial_period_days]"] == "7" and data["subscription_data[metadata][trial]"] == "1"
    # the trial starts: full access while trialing, and the account has now used its trial
    cus = db.one("select stripe_customer_id from audiolab.users where id=%s", (user.id,))["stripe_customer_id"]
    sub = {"id": "sub_trial", "customer": cus, "status": "trialing",
           "metadata": {"user_id": str(user.id), "plan": "professional", "interval": "month"},
           "items": {"data": [{"current_period_end": int(time.time()) + 7 * 86400}]}}
    stripe.subs["sub_trial"] = sub
    assert send(c, sub_event(f"evt_trial_{RUN}", "customer.subscription.updated", sub)).status_code == 200
    assert c.get("/v1/billing/me").json()["plan"] == "professional"
    # cancelled during the trial: back to free, and no second trial
    sub = {**sub, "status": "canceled"}
    stripe.subs["sub_trial"] = sub
    assert send(c, sub_event(f"evt_trial_end_{RUN}", "customer.subscription.deleted", sub)).status_code == 200
    assert c.get("/v1/billing/me").json()["plan"] == "free"
    assert c.post("/v1/billing/checkout", json={"plan": "professional", "interval": "month"}).status_code == 200
    assert "subscription_data[trial_period_days]" not in stripe.calls[-1][2]


def test_no_trial_for_an_earlier_subscriber(client_as, make_user, stripe):
    user = make_user()
    db.execute("update audiolab.users set plan_status = 'canceled' where id = %s", (user.id,))
    c = client_as(user)
    assert c.post("/v1/billing/checkout", json={"plan": "professional", "interval": "year"}).status_code == 200
    assert "subscription_data[trial_period_days]" not in stripe.calls[-1][2]


def test_master_credits_without_a_subscription(client_as, make_user, stripe):
    user = make_user()
    c = client_as(user)
    packs = {p["id"]: p for p in c.get("/v1/billing/plans").json()["credit_packs"]}
    assert [(packs[k]["credits"], packs[k]["price_cents"]) for k in ("single", "ep", "album")] == [(1, 500), (5, 1500), (12, 2500)]
    assert c.post("/v1/billing/credits/checkout", json={"pack": "box"}).status_code == 422
    r = c.post("/v1/billing/credits/checkout", json={"pack": "ep"})
    assert r.status_code == 200
    data = stripe.calls[-1][2]
    assert data["mode"] == "payment" and data["line_items[0][price_data][unit_amount]"] == "1500"
    assert data["metadata[kind]"] == "credit_purchase" and data["success_url"].endswith("/settings?credits=success")
    _, fid, _ = analysed_file(c, muddy_mix_bytes(3))
    stripe.enforce()
    body = dict(target_lufs=-14, ceiling_dbtp=-1)
    assert c.post(f"/v1/audio-files/{fid}/master", json=body).status_code == 202  # Discovery's one free master
    run_worker()
    r = c.post(f"/v1/audio-files/{fid}/master", json=body)
    assert r.status_code == 402 and r.json()["error"]["code"] == "limit_reached"
    # an unpaid session adds nothing; the paid one adds 5 credits, once
    sess = {"id": f"cs_cr_{RUN}", "mode": "payment", "payment_status": "unpaid", "amount_total": 1500,
            "metadata": {"kind": "credit_purchase", "user_id": str(user.id), "pack": "ep"}}
    assert send(c, sub_event(f"evt_cr0_{RUN}", "checkout.session.completed", sess)).status_code == 200
    assert c.get("/v1/billing/me").json()["credits"] == 0
    sess = {**sess, "payment_status": "paid"}
    for i in range(2):
        assert send(c, sub_event(f"evt_cr1_{RUN}_{i}", "checkout.session.async_payment_succeeded", sess)).status_code == 200
    assert c.get("/v1/billing/me").json()["credits"] == 5
    # a master beyond the plan spends a credit; it downloads and exports in every format
    assert c.post(f"/v1/audio-files/{fid}/master", json=body).status_code == 202
    run_worker()
    assert c.get("/v1/billing/me").json()["credits"] == 4
    paid = db.one("select * from audiolab.audio_files where parent_file_id=%s and role='master' "
                  "order by created_at desc limit 1", (fid,))
    assert c.get(f"/v1/audio-files/{paid['id']}/download").status_code == 200
    assert c.post(f"/v1/audio-files/{paid['id']}/exports", json={"format": "wav24"}).status_code == 202
    free = db.one("select * from audiolab.audio_files where parent_file_id=%s and role='master' "
                  "order by created_at asc limit 1", (fid,))
    assert c.get(f"/v1/audio-files/{free['id']}/download").status_code == 402  # the free master stays MP3-only
    # a failed master gives its credit back
    db.execute("update audiolab.processing_jobs set status='failed' where owner_id=%s and params->>'credit'='1'", (user.id,))
    assert c.get("/v1/billing/me").json()["credits"] == 5
