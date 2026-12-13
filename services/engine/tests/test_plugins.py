"""Plugins: lifetime purchases through Stripe, access through subscriptions, downloads."""
import time
import uuid

from souqlab_server import db

from test_billing import RUN, send, stripe  # noqa: F401  (fixture)


def _purchase_event(user, product, session_id, paid=True):
    return {"id": f"evt_pp_{session_id}", "type": "checkout.session.completed",
            "data": {"object": {"id": session_id, "mode": "payment", "payment_status": "paid" if paid else "unpaid",
                                "amount_total": 19900, "client_reference_id": str(user.id),
                                "metadata": {"kind": "plugin_purchase", "user_id": str(user.id), "product": product,
                                             "souqsound_client": "0"}}}}


ALL = ["master", "mix_doctor", "room", "vocal_styles", "keys", "beats", "strings", "chop", "synth", "pads"]


def _none(**k):
    return {p: k.get(p) for p in ALL}


def test_catalog_is_public(client_as, make_user):
    r = client_as(make_user()).get("/v1/plugins").json()
    assert [p["id"] for p in r["plugins"]] == ALL
    prices = {p["id"]: p["price_cents"] for p in r["plugins"]}
    assert prices == {"master": 9900, "mix_doctor": 5900, "room": 3900, "vocal_styles": 9900, "keys": 4900,
                      "beats": 4900, "strings": 5900, "chop": 3900, "synth": 5900, "pads": 3900}
    assert r["bundle"]["price_cents"] == 19900 and r["bundle"]["separately_cents"] == sum(prices.values())
    assert r["bundle"]["souqsound_price_cents"] == 15920
    assert r["included_in"] == {"bundle": ["professional", "partner"], "master_se": ["artist"]}
    assert r["max_activations"] == 3
    released = {p["id"] for p in r["plugins"] if p["released"]}
    assert released == {"master", "mix_doctor", "room", "vocal_styles", "keys", "beats", "strings", "chop", "synth"}


def test_coming_instruments_are_only_in_the_bundle(client_as, make_user, stripe):  # noqa: F811
    c = client_as(make_user())
    assert c.post("/v1/plugins/checkout", json={"product": "pads"}).status_code == 409
    assert c.post("/v1/plugins/checkout", json={"product": "keys"}).status_code == 200


def test_free_account_has_no_plugin(client_as, make_user):
    me = client_as(make_user()).get("/v1/plugins/me").json()
    assert me["access"] == _none()
    assert me["downloads"]["allowed"] is False
    assert me["downloads"]["installers"]["windows"]["available"] is False


def test_lifetime_purchase_through_the_webhook(client_as, make_user, stripe):  # noqa: F811
    user = make_user()
    c = client_as(user)
    assert c.post("/v1/plugins/checkout", json={"product": "everything"}).status_code == 422
    r = c.post("/v1/plugins/checkout", json={"product": "bundle"})
    assert r.status_code == 200
    data = stripe.calls[-1][2]
    assert data["mode"] == "payment" and data["line_items[0][price_data][unit_amount]"] == "19900"
    assert "recurring" not in " ".join(data)
    assert data["metadata[kind]"] == "plugin_purchase" and data["metadata[product]"] == "bundle"
    assert data["success_url"] == "https://lab.example/downloads?purchase=success"
    # Souqsound clients pay 20 % less
    c.post("/v1/plugins/checkout", json={"product": "master", "member_code": "SOUQ2026"})
    assert stripe.calls[-1][2]["line_items[0][price_data][unit_amount]"] == "7920"
    # a plugin that is not out yet is sold only inside the bundle
    from souqlab_server import plugins as plugins_mod
    plugins_mod.PLUGINS["room"]["released"] = False
    try:
        assert c.post("/v1/plugins/checkout", json={"product": "room"}).json()["error"]["code"] == "not_released"
    finally:
        plugins_mod.PLUGINS["room"]["released"] = True
    # returning from Checkout grants nothing; an unpaid session grants nothing
    assert c.get("/v1/plugins/me").json()["access"]["master"] is None
    sid = f"cs_{RUN}_{uuid.uuid4().hex[:6]}"
    assert send(c, _purchase_event(user, "bundle", sid + "u", paid=False)).status_code == 200
    assert c.get("/v1/plugins/me").json()["access"]["master"] is None
    assert send(c, _purchase_event(user, "bundle", sid)).json()["result"] == "applied"
    assert send(c, _purchase_event(user, "bundle", sid)).json()["result"] == "duplicate"
    me = c.get("/v1/plugins/me").json()
    assert set(me["access"].values()) == {"lifetime"}
    assert me["downloads"]["allowed"] is True
    assert db.one("select count(*) as n from audiolab.plugin_purchases where user_id=%s", (user.id,))["n"] == 1
    # already owned: no second payment
    assert c.post("/v1/plugins/checkout", json={"product": "master"}).status_code == 409


def test_single_plugin_purchase(client_as, make_user, stripe):  # noqa: F811
    user = make_user()
    c = client_as(user)
    send(c, _purchase_event(user, "room", f"cs_room_{RUN}_{uuid.uuid4().hex[:6]}"))
    me = c.get("/v1/plugins/me").json()
    assert me["access"] == _none(room="lifetime")
    # the bundle can still be bought
    assert c.post("/v1/plugins/checkout", json={"product": "bundle"}).status_code == 200


def _subscribe(c, user, stripe, plan, status="active"):  # noqa: F811
    cus = f"cus_{uuid.uuid4().hex}"
    db.execute("update audiolab.users set stripe_customer_id=%s where id=%s", (cus, user.id))
    sub = {"id": f"sub_{uuid.uuid4().hex[:8]}", "customer": cus, "status": status,
           "metadata": {"user_id": str(user.id), "plan": plan, "interval": "month"},
           "items": {"data": [{"current_period_end": int(time.time()) + 30 * 86400}]}}
    stripe.subs[sub["id"]] = sub  # the webhook reads the subscription again from Stripe
    send(c, {"id": f"evt_s_{uuid.uuid4().hex}", "type": "customer.subscription.updated", "data": {"object": sub}})
    return sub


def test_subscriptions_include_the_bundle_while_active(client_as, make_user, stripe):  # noqa: F811
    for plan in ("professional", "partner"):
        user = make_user()
        c = client_as(user)
        sub = _subscribe(c, user, stripe, plan)
        me = c.get("/v1/plugins/me").json()
        assert set(me["access"].values()) == {"subscription"} and me["subscription_until"]
        # cancelled: access ends with the subscription
        send(c, {"id": f"evt_c_{uuid.uuid4().hex}", "type": "customer.subscription.deleted",
                 "data": {"object": {**sub, "status": "canceled"}}})
        assert set(c.get("/v1/plugins/me").json()["access"].values()) == {None}


def test_artist_gets_master_se_and_lifetime_wins(client_as, make_user, stripe):  # noqa: F811
    user = make_user()
    c = client_as(user)
    _subscribe(c, user, stripe, "artist")
    assert c.get("/v1/plugins/me").json()["access"] == _none(master="se")
    send(c, _purchase_event(user, "master", f"cs_m_{RUN}_{uuid.uuid4().hex[:6]}"))
    assert c.get("/v1/plugins/me").json()["access"]["master"] == "lifetime"


def test_owner_has_everything(client_as, make_user):
    user = make_user()
    db.execute("update audiolab.users set plan='owner' where id=%s", (user.id,))
    assert set(client_as(user).get("/v1/plugins/me").json()["access"].values()) == {"subscription"}


def test_users_cannot_write_purchases():
    grants = db.all_rows("select privilege_type from information_schema.role_table_grants "
                         "where table_schema='audiolab' and table_name='plugin_purchases' and grantee='authenticated'")
    assert {g["privilege_type"] for g in grants} == {"SELECT"}


def test_installers_are_signed_links_for_licence_holders(client_as, make_user, monkeypatch):
    import dataclasses
    from souqlab_server import api
    version = f"0.9.{uuid.uuid4().hex[:6]}"
    cfg = dataclasses.replace(api.get_settings(), plugin_version=version)
    monkeypatch.setattr(api, "get_settings", lambda: cfg)
    api.storage.put_bytes(f"plugins/releases/{version}/SouqSound-Plugins-{version}-Windows.exe", b"MZ installer")
    free = client_as(make_user()).get("/v1/plugins/me").json()["downloads"]
    assert free["installers"]["windows"]["available"] is True and free["installers"]["windows"]["url"] is None
    owner = make_user()
    db.execute("update audiolab.users set plan='owner' where id=%s", (owner.id,))
    c = client_as(owner)
    d = c.get("/v1/plugins/me").json()["downloads"]["installers"]
    assert d["macos"] == {"available": False, "version": None, "url": None}  # not uploaded yet
    url = d["windows"]["url"]
    assert d["windows"]["version"] == version and "sig=" in url
    r = c.get(url.replace("http://testserver", ""))
    assert r.status_code == 200 and r.content == b"MZ installer"
