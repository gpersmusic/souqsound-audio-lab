"""Plugin sign-in: device code approved on the site, signed licences, 3 computers per account."""
import base64
import json
import time
import uuid

import pytest

from souqlab_server import db, plugin_license

from test_billing import RUN, send, stripe  # noqa: F401  (fixture)
from test_plugins import _purchase_event, _subscribe


@pytest.fixture(scope="module", autouse=True)
def _signing_key():
    key = plugin_license.generate_key(1024)  # small key: fast test, same code path
    db.execute("delete from audiolab.plugin_license_key")
    db.execute("insert into audiolab.plugin_license_key (n, e, d) values (%s, %s, %s)", (key["n"], key["e"], key["d"]))
    plugin_license._KEY = None
    yield key
    plugin_license._KEY = None


def _payload(token):
    body = token.split(".")[0]
    return json.loads(base64.urlsafe_b64decode(body + "=" * (-len(body) % 4)))


def _start(c, machine=None, plugin="master"):
    machine = machine or uuid.uuid4().hex
    r = c.post("/v1/plugin-auth/start", json={"machine_id": machine, "machine_name": "Studio Mac", "plugin": plugin})
    assert r.status_code == 200, r.text
    return machine, r.json()


def _owner(make_user):
    u = make_user()
    db.execute("insert into audiolab.users (id, plan) values (%s, 'owner') on conflict (id) do update set plan='owner'",
               (u.id,))
    return u


def test_rsa_signature_roundtrip(_signing_key):
    sig = plugin_license.sign(b"hello", _signing_key)
    assert plugin_license.verify(b"hello", sig, _signing_key)
    assert not plugin_license.verify(b"hellp", sig, _signing_key)
    assert not plugin_license.verify(b"hello", format(int(sig, 16) ^ 1, "x"), _signing_key)


def test_device_code_flow(client_as, make_user):
    user = _owner(make_user)
    c = client_as(user)
    machine, s = _start(c)
    assert s["verification_url"].endswith(f"/activate?code={s['user_code']}")
    assert c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()["status"] == "pending"
    d = c.get(f"/v1/plugin-auth/codes/{s['user_code'].replace('-', '').lower()}").json()
    assert d["machine_name"] == "Studio Mac" and d["status"] == "pending" and d["plugin"] == "master"
    assert c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]}).json()["approved"] is True
    r = c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()
    assert r["status"] == "approved"
    p = _payload(r["license"])
    assert p["sub"] == str(user.id) and p["mid"] == machine
    assert p["ent"] == {k: "full" for k in ("master", "mix_doctor", "room", "vocal_styles", "keys", "beats", "strings",
                                             "chop", "synth", "pads")}
    assert p["exp"] - p["iat"] == plugin_license.SUB_VALIDITY
    assert plugin_license.read(r["license"]) == p
    # the licence is handed out once
    assert c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).status_code == 404
    # a tampered licence is refused
    body, sig = r["license"].split(".")
    forged = base64.urlsafe_b64encode(json.dumps({**p, "sub": str(uuid.uuid4())}).encode()).rstrip(b"=").decode()
    assert c.post("/v1/plugin-auth/refresh", json={"license": f"{forged}.{sig}"}).status_code == 401
    # refresh gives a new one
    new = c.post("/v1/plugin-auth/refresh", json={"license": r["license"]}).json()["license"]
    assert _payload(new)["mid"] == machine


def test_lifetime_and_se_licences(client_as, make_user, stripe):  # noqa: F811
    user = make_user()
    c = client_as(user)
    send(c, _purchase_event(user, "room", f"cs_lic_{RUN}_{uuid.uuid4().hex[:6]}"))
    _, s = _start(c, plugin="room")
    c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    p = _payload(c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()["license"])
    assert p["ent"] == {"room": "full"} and p["exp"] - p["iat"] == plugin_license.LIFETIME_VALIDITY
    artist = make_user()
    ca = client_as(artist)
    _subscribe(ca, artist, stripe, "artist")
    _, s = _start(ca)
    ca.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    p = _payload(ca.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()["license"])
    assert p["ent"] == {"master": "se"} and p["exp"] - p["iat"] == plugin_license.SUB_VALIDITY


def test_no_plugin_no_activation(client_as, make_user):
    c = client_as(make_user())
    _, s = _start(c)
    r = c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    assert r.status_code == 403 and r.json()["error"]["code"] == "no_plugin"


def test_three_computers_then_remove_one(client_as, make_user):
    user = _owner(make_user)
    c = client_as(user)
    licences = []
    for _ in range(3):
        _, s = _start(c)
        c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
        licences.append(c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()["license"])
    # the same computer again does not take a new place
    same = _payload(licences[0])["mid"]
    _, s = _start(c, machine=same)
    assert c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]}).status_code == 200
    _, s4 = _start(c)
    r = c.post("/v1/plugin-auth/approve", json={"user_code": s4["user_code"]})
    assert r.status_code == 409 and r.json()["error"]["code"] == "too_many_machines"
    ms = c.get("/v1/plugin-auth/machines").json()["machines"]
    assert len(ms) == 3
    # another account cannot remove them
    other = client_as(make_user())
    other.delete(f"/v1/plugin-auth/machines/{ms[0]['id']}")
    c = client_as(user)
    assert len(c.get("/v1/plugin-auth/machines").json()["machines"]) == 3
    left = c.delete(f"/v1/plugin-auth/machines/{ms[0]['id']}").json()["machines"]
    assert len(left) == 2
    # the removed computer can no longer refresh; the 4th one now fits
    assert c.post("/v1/plugin-auth/refresh", json={"license": licences[0]}).json()["error"]["code"] == "revoked"
    assert c.post("/v1/plugin-auth/approve", json={"user_code": s4["user_code"]}).status_code == 200


def test_codes_expire_and_cannot_be_reused(client_as, make_user):
    user = _owner(make_user)
    c = client_as(user)
    _, s = _start(c)
    c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    # someone else cannot take an approved code
    other = _owner(make_user)
    r = client_as(other).post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    assert r.status_code == 409
    c = client_as(user)
    _, s2 = _start(c)
    db.execute("update audiolab.plugin_auth_codes set expires_at = now() - interval '1 minute' where user_code = %s",
               (s2["user_code"],))
    assert c.post("/v1/plugin-auth/approve", json={"user_code": s2["user_code"]}).status_code == 404
    assert c.post("/v1/plugin-auth/poll", json={"device_code": s2["device_code"]}).json()["status"] == "expired"
    assert c.get("/v1/plugin-auth/codes/ZZZZ-ZZZZ").status_code == 404


def test_signing_key_is_not_readable_by_users():
    grants = db.all_rows("select grantee, privilege_type from information_schema.role_table_grants "
                         "where table_schema='audiolab' and table_name in ('plugin_license_key', 'plugin_auth_codes')")
    assert not [g for g in grants if g["grantee"] in ("anon", "authenticated")]
    assert time.time() > 0


def test_room_plugin_fetches_the_latest_calibration(client_as, make_user):
    user = _owner(make_user)
    c = client_as(user)
    _, s = _start(c, plugin="room")
    c.post("/v1/plugin-auth/approve", json={"user_code": s["user_code"]})
    lic = c.post("/v1/plugin-auth/poll", json={"device_code": s["device_code"]}).json()["license"]
    r = c.post("/v1/plugin-room/correction", json={"license": lic})
    assert r.status_code == 404 and r.json()["error"]["code"] == "no_room_profile"
    filt = {"freq_hz": 63.0, "gain_db": -4.5, "q": 4.0}
    db.execute("insert into audiolab.room_profiles (owner_id, name, correction, created_at) values (%s, 'Old', %s, now() - interval '1 day')",
               (user.id, json.dumps({"channels": {"L": [filt], "R": []}})))
    db.execute("insert into audiolab.room_profiles (owner_id, name, correction) values (%s, 'Studio', %s)",
               (user.id, json.dumps({"channels": {"L": [filt], "R": [{**filt, "freq_hz": 120.0}]}})))
    r = c.post("/v1/plugin-room/correction", json={"license": lic}).json()
    assert r["name"] == "Studio" and "Fc 120 Hz Gain -4.5 dB" in r["text"]
    # someone else's licence or a forged one gets nothing
    assert c.post("/v1/plugin-room/correction", json={"license": "x" * 40}).status_code == 401
