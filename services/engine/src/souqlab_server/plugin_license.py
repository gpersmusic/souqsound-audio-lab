"""Plugin sign-in (device code) and signed licences.

1. The plugin calls `start` with its computer's id and name. It gets a secret device code
   (kept by the plugin) and a short user code that it shows and opens on the site.
2. The user, signed in on the site, approves the user code (`approve`). The computer is
   recorded in plugin_activations: at most MAX_ACTIVATIONS active computers per account.
3. The plugin polls with its device code and receives a licence once.
4. The licence is `base64url(json).hex(signature)`, signed with RSA PKCS#1 v1.5 / SHA-256.
   The plugins hold the public modulus and check it offline. It names the computer and,
   per plugin, "full" or "se". The plugin refreshes it online (`refresh`) every day it
   can; offline it stays valid until `exp` (30 days with a subscription, a year when
   everything comes from lifetime purchases). A computer removed on the site gets no
   new licence.
"""
from __future__ import annotations

import base64
import hashlib
import json
import os
import secrets
import time

from . import db, plugins

CODE_TTL = 10 * 60
POLL_INTERVAL = 3
REFRESH_AFTER = 86400
SUB_VALIDITY = 30 * 86400
LIFETIME_VALIDITY = 365 * 86400
MAX_TOKEN_AGE = 400 * 86400  # a licence older than this cannot be refreshed: sign in again
USER_CODE_ALPHABET = "BCDFGHJKLMNPQRSTVWXZ"  # no vowels (no words), no look-alikes
SHA256_DIGEST_INFO = bytes.fromhex("3031300d060960864801650304020105000420")


class LicenseError(Exception):
    def __init__(self, status: int, code: str, message: str, details: dict | None = None):
        super().__init__(message)
        self.status, self.code, self.message, self.details = status, code, message, details or {}


# ------------------------------------------------------------------ RSA (stdlib only)
def _probable_prime(bits: int) -> int:
    small = [p for p in range(3, 2000, 2) if all(p % q for q in range(3, int(p**0.5) + 1, 2))]
    while True:
        c = secrets.randbits(bits) | (1 << (bits - 1)) | (1 << (bits - 2)) | 1
        if any(c % p == 0 for p in small):
            continue
        d, r = c - 1, 0
        while d % 2 == 0:
            d //= 2
            r += 1
        for _ in range(40):
            x = pow(secrets.randbelow(c - 3) + 2, d, c)
            if x in (1, c - 1):
                continue
            for _ in range(r - 1):
                x = pow(x, 2, c)
                if x == c - 1:
                    break
            else:
                break
        else:
            return c


def generate_key(bits: int = 2048) -> dict:
    e = 65537
    while True:
        p, q = _probable_prime(bits // 2), _probable_prime(bits // 2)
        phi = (p - 1) * (q - 1)
        n = p * q
        if p != q and n.bit_length() == bits and phi % e:
            return {"n": format(n, "x"), "e": e, "d": format(pow(e, -1, phi), "x")}


def _em(message: bytes, k: int) -> int:
    t = SHA256_DIGEST_INFO + hashlib.sha256(message).digest()
    return int.from_bytes(b"\x00\x01" + b"\xff" * (k - len(t) - 3) + b"\x00" + t, "big")


def sign(message: bytes, key: dict) -> str:
    n, d = int(key["n"], 16), int(key["d"], 16)
    k = (n.bit_length() + 7) // 8
    return format(pow(_em(message, k), d, n), "x")


def verify(message: bytes, sig_hex: str, key: dict) -> bool:
    n, e = int(key["n"], 16), int(key.get("e", 65537))
    try:
        s = int(sig_hex, 16)
    except ValueError:
        return False
    k = (n.bit_length() + 7) // 8
    return 0 < s < n and pow(s, e, n) == _em(message, k)


_KEY: dict | None = None


def key() -> dict:
    """PLUGIN_LICENSE_KEY ("n:d" in hex) if set, otherwise the row in plugin_license_key (made on first use)."""
    global _KEY
    if _KEY is None:
        env = os.environ.get("PLUGIN_LICENSE_KEY", "").strip()
        if env:
            n, d = env.split(":", 1)
            _KEY = {"n": n.strip().lower(), "e": 65537, "d": d.strip().lower()}
        else:
            row = db.one("select n, e, d from audiolab.plugin_license_key where id = 1")
            if not row:
                # first use: the server makes its own key; the plugins are built with its
                # public modulus (plugins/common/license_public_key.txt)
                k = generate_key()
                db.execute("""insert into audiolab.plugin_license_key (id, n, e, d) values (1, %s, %s, %s)
                              on conflict (id) do nothing""", (k["n"], k["e"], k["d"]))
                row = db.one("select n, e, d from audiolab.plugin_license_key where id = 1")
            _KEY = {"n": row["n"].lower(), "e": row["e"], "d": row["d"].lower()}
    return _KEY


def _b64(b: bytes) -> str:
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()


def _unb64(s: str) -> bytes:
    return base64.urlsafe_b64decode(s + "=" * (-len(s) % 4))


def issue(payload: dict) -> str:
    body = _b64(json.dumps(payload, separators=(",", ":"), sort_keys=True).encode())
    return f"{body}.{sign(body.encode(), key())}"


def read(token: str) -> dict | None:
    """The payload of a licence signed by us (expired or not), or None."""
    try:
        body, sig = token.strip().split(".", 1)
        if not verify(body.encode(), sig, key()):
            return None
        return json.loads(_unb64(body))
    except (ValueError, json.JSONDecodeError):
        return None


# ------------------------------------------------------------------ licences
def licence_for(user_id, email: str | None, machine_id: str) -> str:
    ent = plugins.entitlements(user_id)
    access = {k: ("se" if v == "se" else "full") for k, v in ent["access"].items() if v}
    now = int(time.time())
    lifetime_only = bool(access) and all(v == "lifetime" for v in ent["access"].values() if v)
    payload = {"v": 1, "sub": str(user_id), "email": email or "", "mid": machine_id, "ent": access,
               "plan": ent["plan"], "iat": now, "refresh": now + REFRESH_AFTER,
               "exp": now + (LIFETIME_VALIDITY if lifetime_only else SUB_VALIDITY)}
    return issue(payload)


def _email(user_id) -> str | None:
    row = db.one("select email from auth.users where id = %s", (user_id,))
    return row["email"] if row else None


# ------------------------------------------------------------------ device code flow
def _user_code() -> str:
    c = "".join(secrets.choice(USER_CODE_ALPHABET) for _ in range(8))
    return f"{c[:4]}-{c[4:]}"


def normalise_code(code: str) -> str:
    c = "".join(ch for ch in (code or "").upper() if ch.isalnum())
    return f"{c[:4]}-{c[4:]}" if len(c) == 8 else ""


def start(machine_id: str, machine_name: str, plugin: str, app_url: str) -> dict:
    db.execute("delete from audiolab.plugin_auth_codes where expires_at < now() - interval '1 day'")
    device = secrets.token_urlsafe(32)
    for _ in range(5):
        code = _user_code()
        try:
            db.execute("""insert into audiolab.plugin_auth_codes
                          (device_hash, user_code, machine_id, machine_name, plugin, expires_at)
                          values (%s, %s, %s, %s, %s, now() + make_interval(secs => %s))""",
                       (hashlib.sha256(device.encode()).hexdigest(), code, machine_id, machine_name.strip()[:120] or "?",
                        plugin, CODE_TTL))
            break
        except Exception as e:  # a user code already in use: draw another one
            if "unique" not in str(e).lower():
                raise
    else:
        raise LicenseError(503, "busy", "Réessaie dans un instant.")
    return {"device_code": device, "user_code": code, "verification_url": f"{app_url}/activate?code={code}",
            "interval": POLL_INTERVAL, "expires_in": CODE_TTL}


def _pending(user_code: str) -> dict:
    row = db.one("""select * from audiolab.plugin_auth_codes where user_code = %s""", (normalise_code(user_code),))
    if not row or row["expires_at"].timestamp() < time.time():
        raise LicenseError(404, "code_not_found", "Ce code n’existe pas ou a expiré. Relance l’activation dans le plugin.")
    return row


def describe(user_id, user_code: str) -> dict:
    row = _pending(user_code)
    return {"user_code": row["user_code"], "machine_name": row["machine_name"], "plugin": row["plugin"],
            "status": row["status"] if row["status"] == "pending" or row["user_id"] == user_id else "used",
            "machines": machines(user_id), "max_activations": plugins.MAX_ACTIVATIONS}


def activate_machine(user_id, machine_id: str, machine_name: str) -> None:
    with db.conn() as c, c.transaction():
        # one approval at a time per account, so two computers cannot both take the last place
        c.execute("select id from audiolab.users where id = %s for update", (user_id,))
        mine = c.execute("""select id, revoked_at from audiolab.plugin_activations
                            where user_id = %s and machine_id = %s""", (user_id, machine_id)).fetchone()
        if not mine or mine["revoked_at"] is not None:
            n = c.execute("""select count(*) as n from audiolab.plugin_activations
                             where user_id = %s and revoked_at is null""", (user_id,)).fetchone()["n"]
            if n >= plugins.MAX_ACTIVATIONS:
                raise LicenseError(409, "too_many_machines",
                                   f"Tes plugins sont déjà activés sur {plugins.MAX_ACTIVATIONS} ordinateurs. "
                                   "Retire-en un pour activer celui-ci.")
        c.execute("""insert into audiolab.plugin_activations (user_id, machine_id, machine_name)
                     values (%s, %s, %s)
                     on conflict (user_id, machine_id) do update
                       set machine_name = excluded.machine_name, revoked_at = null, last_seen_at = now()""",
                  (user_id, machine_id, machine_name))


def approve(user_id, user_code: str) -> dict:
    row = _pending(user_code)
    if row["status"] != "pending":
        if row["user_id"] == user_id:
            return {"approved": True, "machine_name": row["machine_name"]}
        raise LicenseError(409, "code_used", "Ce code a déjà été utilisé.")
    if not any(plugins.entitlements(user_id)["access"].values()):
        raise LicenseError(403, "no_plugin", "Ton compte n’a accès à aucun plugin pour l’instant.")
    activate_machine(user_id, row["machine_id"], row["machine_name"])
    db.execute("""update audiolab.plugin_auth_codes set status = 'approved', user_id = %s
                  where id = %s and status = 'pending'""", (user_id, row["id"]))
    return {"approved": True, "machine_name": row["machine_name"]}


def poll(device_code: str) -> dict:
    h = hashlib.sha256((device_code or "").encode()).hexdigest()
    row = db.one("select * from audiolab.plugin_auth_codes where device_hash = %s", (h,))
    if not row or row["status"] == "consumed":
        raise LicenseError(404, "code_not_found", "Code inconnu.")
    if row["status"] == "pending":
        if row["expires_at"].timestamp() < time.time():
            return {"status": "expired"}
        return {"status": "pending", "interval": POLL_INTERVAL}
    # the licence is handed out once: two polls at the same moment cannot both get it
    if not db.one("update audiolab.plugin_auth_codes set status = 'consumed' where id = %s and status = 'approved' "
                  "returning id", (row["id"],)):
        raise LicenseError(404, "code_not_found", "Code inconnu.")
    token = licence_for(row["user_id"], _email(row["user_id"]), row["machine_id"])
    return {"status": "approved", "license": token}


def _active(token: str) -> dict:
    """The payload of a licence whose computer is still on the account."""
    p = read(token)
    if not p or p.get("v") != 1 or time.time() - p.get("iat", 0) > MAX_TOKEN_AGE:
        raise LicenseError(401, "invalid_license", "Licence invalide : reconnecte le plugin à ton compte.")
    row = db.one("""update audiolab.plugin_activations set last_seen_at = now()
                    where user_id = %s and machine_id = %s and revoked_at is null returning id""", (p["sub"], p["mid"]))
    if not row:
        raise LicenseError(401, "revoked", "Cet ordinateur a été retiré de ton compte : reconnecte le plugin.")
    return p


def refresh(token: str) -> dict:
    p = _active(token)
    return {"license": licence_for(p["sub"], _email(p["sub"]), p["mid"])}


def account(token: str) -> str:
    """The user id behind a plugin's licence (computer still active)."""
    return _active(token)["sub"]


def machines(user_id) -> list[dict]:
    rows = db.all_rows("""select id, machine_name, created_at, last_seen_at from audiolab.plugin_activations
                          where user_id = %s and revoked_at is null order by created_at""", (user_id,))
    return [{"id": str(r["id"]), "name": r["machine_name"], "activated_at": r["created_at"].isoformat(),
             "last_seen_at": r["last_seen_at"].isoformat()} for r in rows]


MAX_REMOVALS_PER_MONTH = 3  # removing then adding computers in a loop would beat MAX_ACTIVATIONS


def remove_machine(user_id, activation_id) -> None:
    n = db.one("""select count(*) as n from audiolab.plugin_activations
                  where user_id = %s and revoked_at > now() - interval '30 days'""", (user_id,))["n"]
    if n >= MAX_REMOVALS_PER_MONTH:
        raise LicenseError(429, "too_many_removals",
                           f"Tu as déjà retiré {MAX_REMOVALS_PER_MONTH} ordinateurs ces 30 derniers jours. "
                           "Écris-nous si tu as besoin d’en retirer un autre.")
    db.execute("""update audiolab.plugin_activations set revoked_at = now()
                  where id = %s and user_id = %s and revoked_at is null""", (activation_id, user_id))
