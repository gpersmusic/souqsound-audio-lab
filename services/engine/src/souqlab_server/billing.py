"""Subscriptions: plans, limits, and Stripe Checkout / Billing Portal / webhooks.

Stripe is called over its REST API with httpx. Prices are sent inline with each
Checkout session (price_data), so nothing has to be created in the Stripe
dashboard first. The plan stored on a user changes only when a signed Stripe
webhook says so, never because a browser came back from Checkout.
"""
from __future__ import annotations

import hashlib
import hmac
import os
import time
from datetime import datetime, timezone

import httpx

from . import db
from .config import get_settings

STRIPE_API = os.environ.get("STRIPE_API_BASE", "https://api.stripe.com/v1")  # overridable for local tests

# prices in euro cents, VAT included. Prices only apply to new checkouts: each subscription carries
# its own price in Stripe, so existing subscribers keep what they pay (December 2026: Artist 25 -> 15 EUR,
# Professional 29 -> 35 EUR a month; yearly is 40 % off twelve months).
# processing/exports: None means unlimited. "scope": "total" counts since the account was created,
# "month" counts since the first of the month.
PLANS: dict[str, dict] = {
    "free": {"name": "Découverte", "month": 0, "year": 0, "processing": 1, "exports": None, "scope": "total",
             "export_formats": ["mp3_320"], "download_processed": False, "corrections": True, "storage_gb": 1},
    "artist": {"name": "Artist", "month": 1500, "year": 10800, "processing": None, "exports": None,
               "export_formats": ["wav16", "mp3_320"], "download_processed": True, "corrections": False,
               "storage_gb": 20},
    "professional": {"name": "Professional", "month": 3500, "year": 25200, "processing": None, "exports": None,
                     "export_formats": None, "download_processed": True, "corrections": True, "storage_gb": 50,
                     "featured": True},
    "partner": {"name": "Partner", "month": 9900, "year": 94800, "processing": None, "exports": None,
                "export_formats": None, "download_processed": True, "corrections": True, "storage_gb": 200,
                "priority": True},
    # earlier offers, no longer sold: kept so that existing subscribers keep their rights
    "member": {"name": "Membre Souqsound", "month": 500, "year": 5000, "processing": 30, "exports": None,
               "export_formats": None, "download_processed": True, "storage_gb": 10, "hidden": True},
    "standard": {"name": "Standard", "month": 900, "year": 9000, "processing": 30, "exports": None,
                 "export_formats": None, "download_processed": True, "storage_gb": 10, "hidden": True},
    "studio": {"name": "Studio", "month": 1900, "year": 19000, "processing": 100, "exports": None,
               "export_formats": None, "download_processed": True, "storage_gb": 50, "hidden": True},
    # the platform owner: every right, no limit, never billed. Set by hand in the database, never sold.
    "owner": {"name": "Propriétaire", "month": 0, "year": 0, "processing": None, "exports": None,
              "export_formats": None, "download_processed": True, "storage_gb": None, "hidden": True},
}
FOR_SALE = ("artist", "professional", "partner")
PAID = FOR_SALE + ("member", "standard", "studio")  # plans a Stripe subscription can hold
ACTIVE_STATUSES = ("active", "trialing", "past_due")  # past_due keeps access while Stripe retries the card
# masters without a subscription (VAT included): one credit = one master, downloadable and
# exportable in every format
CREDIT_PACKS: dict[str, dict] = {
    "single": {"name": "1 master", "credits": 1, "price": 500},
    "ep": {"name": "EP · 5 masters", "credits": 5, "price": 1500},
    "album": {"name": "Album · 12 masters", "credits": 12, "price": 2500},
}

# free trial in days, granted once per account (never to anyone who has already held a subscription)
TRIAL_DAYS = {"professional": 7}
SOUQSOUND_DISCOUNT_PCT = 20  # Souqsound clients (valid member code): -20 % on every paid plan


def discounted(cents: int) -> int:
    return round(cents * (100 - SOUQSOUND_DISCOUNT_PCT) / 100)


class BillingError(Exception):
    def __init__(self, status: int, code: str, message: str):
        super().__init__(message)
        self.status, self.code, self.message = status, code, message


def configured() -> bool:
    return bool(get_settings().stripe_secret_key)


def public_plans() -> list[dict]:
    return [{"id": k, "name": v["name"], "month_cents": v["month"], "year_cents": v["year"],
             "souqsound_month_cents": discounted(v["month"]), "souqsound_year_cents": discounted(v["year"]),
             "processing": v["processing"], "exports": v["exports"], "scope": v.get("scope", "month"),
             "export_formats": v["export_formats"], "download_processed": v["download_processed"],
             "corrections": v.get("corrections", True), "storage_gb": v["storage_gb"],
             "featured": bool(v.get("featured")), "priority": bool(v.get("priority")),
             "trial_days": TRIAL_DAYS.get(k, 0)}
            for k, v in PLANS.items() if not v.get("hidden")]


def member_code_ok(code: str | None) -> bool:
    """A Souqsound client code is valid when it is one of the shared codes in
    SOUQSOUND_MEMBER_CODES, or when Souqsound confirms it: every Souqsound
    account has its own code (SQS-XXXX-XXXX), valid while its distribution
    subscription is active."""
    s = get_settings()
    codes = [c.strip().upper() for c in (s.member_codes or "").split(",") if c.strip()]
    given = "".join((code or "").split()).upper()
    if not given:
        return False
    # compare bytes: compare_digest raises TypeError on non-ASCII str (e.g. a code typed in Arabic)
    if any(hmac.compare_digest(given.encode(), c.encode()) for c in codes):
        return True
    if not (s.souqsound_verify_url and s.souqsound_verify_secret):
        return False
    try:
        r = httpx.post(s.souqsound_verify_url, json={"code": given},
                       headers={"Authorization": f"Bearer {s.souqsound_verify_secret}"}, timeout=8)
    except httpx.HTTPError:
        raise BillingError(503, "member_code_unavailable",
                           "Impossible de vérifier le code client Souqsound pour le moment. Réessaie dans un instant.")
    if r.status_code != 200:
        raise BillingError(503, "member_code_unavailable",
                           "Impossible de vérifier le code client Souqsound pour le moment. Réessaie dans un instant.")
    try:
        return r.json().get("valid") is True
    except ValueError:
        return False


# ------------------------------------------------------------------ limits
def _month_start() -> datetime:
    now = datetime.now(timezone.utc)
    return now.replace(day=1, hour=0, minute=0, second=0, microsecond=0)


def user_plan(user_id) -> dict:
    row = db.one("select plan, plan_status, plan_interval, current_period_end, stripe_customer_id "
                 "from audiolab.users where id = %s", (user_id,)) or {}
    return {"plan": row.get("plan") or "free", "status": row.get("plan_status"),
            "interval": row.get("plan_interval"), "current_period_end": row.get("current_period_end"),
            "has_customer": bool(row.get("stripe_customer_id"))}


def usage(user_id, scope: str = "month") -> dict:
    since = _month_start() if scope == "month" else datetime(2000, 1, 1, tzinfo=timezone.utc)
    proc = db.one("select count(*) as n from audiolab.processing_jobs where owner_id = %s and kind in "
                  "('render', 'master') and status <> 'failed' and created_at >= %s", (user_id, since))["n"]
    exp = db.one("select count(*) as n from audiolab.processing_jobs where owner_id = %s and kind = 'export' "
                 "and status <> 'failed' and created_at >= %s", (user_id, since))["n"]
    return {"since": since.isoformat(), "scope": scope, "processing": proc, "exports": exp}


def credits_balance(user_id) -> int:
    """Credits bought minus masters paid with a credit (a failed master gives its credit back)."""
    bought = db.one("select coalesce(sum(credits), 0) as n from audiolab.credit_purchases where user_id = %s",
                    (user_id,))["n"]
    spent = db.one("select count(*) as n from audiolab.processing_jobs where owner_id = %s and kind = 'master' "
                   "and params->>'credit' = '1' and status <> 'failed'", (user_id,))["n"]
    return max(0, int(bought) - int(spent))


def credit_master(user_id, f: dict | None) -> bool:
    """True when `f` is a master made with a credit: it downloads and exports like a paid one."""
    if not f or f.get("role") != "master" or not f.get("chain_id"):
        return False
    return bool(db.one("select 1 from audiolab.processing_jobs where owner_id = %s and kind = 'master' "
                       "and params->>'credit' = '1' and params->>'chain_id' = %s limit 1", (user_id, str(f["chain_id"]))))


def check(user_id, action: str, export_format: str | None = None, f: dict | None = None) -> str | None:
    """Raises BillingError(402) when the user's plan does not allow `action`.
    Returns 'credit' when a master is allowed only by spending a master credit.
    Does nothing while billing is not enforced (BILLING_ENFORCED unset)."""
    if not get_settings().billing_enforced:
        return None
    plan = PLANS.get(user_plan(user_id)["plan"], PLANS["free"])
    scope = plan.get("scope", "month")
    period = "in total" if scope == "total" else "a month"
    if action in ("process", "correct"):
        if action == "correct" and not plan.get("corrections", True):
            raise BillingError(402, "plan_corrections", "Rendering corrections after mastering needs the "
                                                        "Professional or Partner plan.")
        if plan["processing"] is not None and usage(user_id, scope)["processing"] >= plan["processing"]:
            if action == "process" and credits_balance(user_id) > 0:
                return "credit"
            raise BillingError(402, "limit_reached",
                               f"Your plan includes {plan['processing']} master or correction {period} and it is used. "
                               "Choose a subscription to continue.")
    elif action == "export":
        if credit_master(user_id, f):
            return None
        if plan["export_formats"] is not None and export_format not in plan["export_formats"]:
            allowed = ", ".join(f.replace("_", " ").upper() for f in plan["export_formats"])
            raise BillingError(402, "plan_format", f"This format needs a higher plan. Your plan exports {allowed}.")
        if plan["exports"] is not None and usage(user_id, scope)["exports"] >= plan["exports"]:
            raise BillingError(402, "limit_reached",
                               f"Your plan includes {plan['exports']} exports {period} and they are used.")
    elif action == "download_processed":
        if not plan["download_processed"] and not credit_master(user_id, f):
            raise BillingError(402, "plan_download", "Downloading masters and renders needs a subscription. "
                                                     "On the Discovery plan, export them as MP3.")


# ------------------------------------------------------------------ Stripe
def _stripe(method: str, path: str, data: dict | None = None) -> dict:
    s = get_settings()
    r = httpx.request(method, f"{STRIPE_API}{path}", data=data, auth=(s.stripe_secret_key, ""), timeout=20)
    if r.status_code >= 400:
        msg = (r.json().get("error") or {}).get("message", "Stripe error") if r.headers.get(
            "content-type", "").startswith("application/json") else "Stripe error"
        raise BillingError(502, "stripe_error", msg)
    return r.json()


def _customer(user) -> str:
    row = db.one("select stripe_customer_id from audiolab.users where id = %s", (user.id,))
    if row and row["stripe_customer_id"]:
        return row["stripe_customer_id"]
    c = _stripe("POST", "/customers", {"email": user.email or "", "metadata[user_id]": str(user.id)})
    db.execute("update audiolab.users set stripe_customer_id = %s where id = %s", (c["id"], user.id))
    return c["id"]


_VAT_FR: dict[str, str] = {}  # secret key -> txr_ id, so the rate is looked up once per key


def _vat_fr_rate() -> str:
    """The inclusive 20 % French VAT rate (country FR), created in Stripe the first time.
    Checkout applies it only when the billing address is in France."""
    key = get_settings().stripe_secret_key or ""
    if key not in _VAT_FR:
        found = [r for r in _stripe("GET", "/tax_rates?active=true&inclusive=true&limit=100").get("data", [])
                 if (r.get("metadata") or {}).get("souqlab") == "vat_fr"]
        rate = found[0] if found else _stripe("POST", "/tax_rates", {
            "display_name": "TVA", "description": "TVA France 20 %", "percentage": "20", "inclusive": "true",
            "country": "FR", "jurisdiction": "FR", "tax_type": "vat", "metadata[souqlab]": "vat_fr"})
        _VAT_FR[key] = rate["id"]
    return _VAT_FR[key]


def checkout(user, plan: str, interval: str, member_code: str | None) -> str:
    if not configured():
        raise BillingError(503, "billing_unavailable", "Le paiement en ligne n’est pas encore ouvert.")
    if plan not in FOR_SALE or interval not in ("month", "year"):
        raise BillingError(422, "invalid_plan", "Unknown plan.")
    souqsound = bool((member_code or "").strip())
    if souqsound and not member_code_ok(member_code):
        raise BillingError(403, "member_code", "Ce code client Souqsound n’est pas valide.")
    current = user_plan(user.id)
    if current["plan"] == "owner":
        raise BillingError(409, "owner_account", "Ce compte propriétaire a déjà tous les droits, sans abonnement.")
    if current["plan"] in PAID and current["status"] in ACTIVE_STATUSES:
        raise BillingError(409, "already_subscribed", "Tu as déjà un abonnement : modifie-le depuis les Réglages.")
    s = get_settings()
    p = PLANS[plan]
    amount = discounted(p[interval]) if souqsound else p[interval]
    meta = {"user_id": str(user.id), "plan": plan, "interval": interval, "souqsound_client": "1" if souqsound else "0"}
    data = {
        "mode": "subscription",
        "customer": _customer(user),
        "client_reference_id": str(user.id),
        "line_items[0][quantity]": "1",
        "line_items[0][price_data][currency]": "eur",
        "line_items[0][price_data][unit_amount]": str(amount),
        "line_items[0][price_data][tax_behavior]": "inclusive",
        "line_items[0][price_data][recurring][interval]": interval,
        "line_items[0][price_data][product_data][name]": f"Souqsound Audio Lab · {p['name']}"
                                                       + (f" (client Souqsound -{SOUQSOUND_DISCOUNT_PCT} %)" if souqsound else ""),
        "success_url": f"{s.app_url}/settings?billing=success",
        "cancel_url": f"{s.app_url}/?billing=cancelled#offres",
        # promotion codes (seasonal offers) are created in Stripe; they never stack with the client discount
        "allow_promotion_codes": "false" if souqsound else "true",
        # Invoice details: the buyer's billing address (and VAT number for businesses)
        # is collected and saved on the customer, so each invoice is complete.
        "billing_address_collection": "required",
        "tax_id_collection[enabled]": "true",
        "customer_update[address]": "auto",
        "customer_update[name]": "auto",
    }
    trial = TRIAL_DAYS.get(plan, 0)
    if trial and trial_available(user.id):
        data["subscription_data[trial_period_days]"] = str(trial)
        meta["trial"] = "1"
    if s.vat_france:  # French VAT 20 % for buyers with a French billing address only (prices stay TTC)
        data["line_items[0][dynamic_tax_rates][0]"] = _vat_fr_rate()
    for k, v in meta.items():
        data[f"metadata[{k}]"] = v
        data[f"subscription_data[metadata][{k}]"] = v
    return _stripe("POST", "/checkout/sessions", data)["url"]


def public_credit_packs() -> list[dict]:
    return [{"id": k, "credits": v["credits"], "price_cents": v["price"]} for k, v in CREDIT_PACKS.items()]


def credits_checkout(user, pack: str) -> str:
    """Stripe Checkout (payment mode) for a pack of master credits."""
    if not configured():
        raise BillingError(503, "billing_unavailable", "Le paiement en ligne n’est pas encore ouvert.")
    if pack not in CREDIT_PACKS:
        raise BillingError(422, "invalid_pack", "Unknown pack.")
    if user_plan(user.id)["plan"] == "owner":
        raise BillingError(409, "owner_account", "Ce compte propriétaire a déjà tous les droits, sans abonnement.")
    s = get_settings()
    p = CREDIT_PACKS[pack]
    meta = {"kind": "credit_purchase", "user_id": str(user.id), "pack": pack}
    data = {
        "mode": "payment",
        "customer": _customer(user),
        "client_reference_id": str(user.id),
        "line_items[0][quantity]": "1",
        "line_items[0][price_data][currency]": "eur",
        "line_items[0][price_data][unit_amount]": str(p["price"]),
        "line_items[0][price_data][tax_behavior]": "inclusive",
        "line_items[0][price_data][product_data][name]": f"Souqsound Audio Lab · {p['name']}",
        "success_url": f"{s.app_url}/settings?credits=success",
        "cancel_url": f"{s.app_url}/settings?credits=cancelled",
        "allow_promotion_codes": "true",
        "billing_address_collection": "required",
        "tax_id_collection[enabled]": "true",
        "customer_update[address]": "auto",
        "customer_update[name]": "auto",
        "invoice_creation[enabled]": "true",
    }
    if s.vat_france:
        data["line_items[0][dynamic_tax_rates][0]"] = _vat_fr_rate()
    for k, v in meta.items():
        data[f"metadata[{k}]"] = v
        data[f"payment_intent_data[metadata][{k}]"] = v
    return _stripe("POST", "/checkout/sessions", data)["url"]


def apply_credit_checkout(session: dict) -> str | None:
    """checkout.session.completed for a credit pack: adds the credits once it is paid."""
    meta = session.get("metadata") or {}
    uid = meta.get("user_id") or session.get("client_reference_id")
    pack = meta.get("pack")
    if not uid or pack not in CREDIT_PACKS or session.get("payment_status") != "paid":
        return None
    db.execute("""insert into audiolab.credit_purchases (user_id, pack, credits, stripe_session_id, amount_cents)
                  values (%s, %s, %s, %s, %s) on conflict (stripe_session_id) do nothing""",
               (uid, pack, CREDIT_PACKS[pack]["credits"], session.get("id"), session.get("amount_total")))
    return str(uid)


def trial_available(user_id) -> bool:
    """A trial is for accounts that have never held a subscription (trial or paid)."""
    row = db.one("select trial_used, plan_status from audiolab.users where id = %s", (user_id,))
    return bool(row) and not row["trial_used"] and row["plan_status"] is None


def portal(user) -> str:
    if not configured():
        raise BillingError(503, "billing_unavailable", "Le paiement en ligne n’est pas encore ouvert.")
    row = db.one("select stripe_customer_id from audiolab.users where id = %s", (user.id,))
    if not row or not row["stripe_customer_id"]:
        raise BillingError(404, "no_customer", "You have no subscription to manage yet.")
    return _stripe("POST", "/billing_portal/sessions",
                   {"customer": row["stripe_customer_id"], "return_url": f"{get_settings().app_url}/settings"})["url"]


def verify_signature(payload: bytes, header: str | None, secret: str, tolerance: int = 300) -> None:
    """Stripe-Signature: t=<unix>,v1=<hex hmac-sha256 of "t.payload">."""
    if not header or not secret:
        raise BillingError(400, "bad_signature", "Missing signature.")
    parts = dict(p.split("=", 1) for p in header.split(",") if "=" in p)
    sigs = [v for k, v in (p.split("=", 1) for p in header.split(",") if "=" in p) if k == "v1"]
    try:
        t = int(parts.get("t", ""))
    except ValueError:
        raise BillingError(400, "bad_signature", "Bad signature header.")
    expected = hmac.new(secret.encode(), f"{t}.".encode() + payload, hashlib.sha256).hexdigest()
    if not any(hmac.compare_digest(expected, s) for s in sigs):
        raise BillingError(400, "bad_signature", "Signature does not match.")
    if abs(time.time() - t) > tolerance:
        raise BillingError(400, "bad_signature", "Signature is too old.")


def _period_end(sub: dict):
    ts = sub.get("current_period_end")
    if ts is None:  # newer API versions keep it on the subscription items
        items = (sub.get("items") or {}).get("data") or []
        ts = items[0].get("current_period_end") if items else None
    return datetime.fromtimestamp(ts, timezone.utc) if ts else None


def _apply_subscription(sub: dict) -> str | None:
    meta = sub.get("metadata") or {}
    row = db.one("select id from audiolab.users where stripe_customer_id = %s", (sub.get("customer"),))
    user_id = (row or {}).get("id") or meta.get("user_id")
    if not user_id:
        return None
    if user_plan(user_id)["plan"] == "owner":  # the owner's rights never depend on a subscription
        return str(user_id)
    status = sub.get("status")
    plan = meta.get("plan") if meta.get("plan") in PAID else None
    interval = meta.get("interval") if meta.get("interval") in ("month", "year") else None
    if status in ACTIVE_STATUSES and plan:
        db.execute("""update audiolab.users set plan = %s, plan_interval = %s, plan_status = %s,
                      current_period_end = %s, stripe_subscription_id = %s, trial_used = true,
                      stripe_customer_id = coalesce(stripe_customer_id, %s), updated_at = now() where id = %s""",
                   (plan, interval, status, _period_end(sub), sub.get("id"), sub.get("customer"), user_id))
    else:  # canceled, unpaid, incomplete_expired...: back to free
        db.execute("""update audiolab.users set plan = 'free', plan_status = %s, current_period_end = null,
                      stripe_subscription_id = null, updated_at = now()
                      where id = %s and (stripe_subscription_id is null or stripe_subscription_id = %s)""",
                   (status, user_id, sub.get("id")))
    return str(user_id)


def handle_event(event: dict) -> str:
    """Applies one verified Stripe event once. Returns 'applied', 'duplicate' or 'ignored'."""
    eid, typ = event.get("id"), event.get("type", "")
    if not eid:
        raise BillingError(400, "bad_event", "Event without id.")
    if db.one("select 1 from audiolab.billing_events where id = %s", (eid,)):
        return "duplicate"
    obj = (event.get("data") or {}).get("object") or {}
    user_id = None
    if typ in ("customer.subscription.created", "customer.subscription.updated"):
        # Stripe does not deliver events in order: an old "updated" (active) may arrive after the
        # cancellation. The subscription is therefore read again from Stripe, which is always current.
        if not obj.get("id"):
            raise BillingError(400, "bad_event", "Subscription without id.")
        user_id = _apply_subscription(_stripe("GET", f"/subscriptions/{obj['id']}"))
    elif typ == "customer.subscription.deleted":  # final: a deleted subscription never comes back
        user_id = _apply_subscription(obj)
    elif typ in ("checkout.session.completed", "checkout.session.async_payment_succeeded") and obj.get("mode") == "payment" \
            and (obj.get("metadata") or {}).get("kind") == "plugin_purchase":
        from . import plugins  # lifetime plugin licence
        user_id = plugins.apply_checkout(obj)
    elif typ in ("checkout.session.completed", "checkout.session.async_payment_succeeded") and obj.get("mode") == "payment" \
            and (obj.get("metadata") or {}).get("kind") == "credit_purchase":
        user_id = apply_credit_checkout(obj)
    elif typ == "checkout.session.completed" and obj.get("mode") == "subscription":
        uid = (obj.get("metadata") or {}).get("user_id") or obj.get("client_reference_id")
        if uid and obj.get("customer"):
            db.execute("update audiolab.users set stripe_customer_id = coalesce(stripe_customer_id, %s) where id = %s",
                       (obj["customer"], uid))
        if obj.get("subscription"):
            user_id = _apply_subscription(_stripe("GET", f"/subscriptions/{obj['subscription']}"))
    else:
        db.execute("insert into audiolab.billing_events (id, type) values (%s, %s) on conflict do nothing", (eid, typ))
        return "ignored"
    db.execute("insert into audiolab.billing_events (id, type, user_id) values (%s, %s, %s) on conflict do nothing",
               (eid, typ, user_id))
    return "applied"
