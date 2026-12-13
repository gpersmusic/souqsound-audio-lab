"""SouqSound plugins (VST3 / AU): who may use which plugin, lifetime purchases, downloads.

Access comes from two sources:
* a subscription, for as long as it is active: Professional and Partner include the
  whole bundle, Artist includes "Master SE" (a lighter Master);
* a lifetime purchase from the Plugins page (Stripe Checkout in payment mode), either the
  bundle or one plugin. A purchase is recorded only from the signed Stripe webhook.
"""
from __future__ import annotations

from . import billing, db
from .billing import ACTIVE_STATUSES, SOUQSOUND_DISCOUNT_PCT, BillingError, discounted

# prices in euro cents, VAT included (lifetime licence). A plugin is sold on its own only once
# it is released; the bundle includes the coming ones as they are released.
PLUGINS: dict[str, dict] = {
    "master": {"name": "SouqSound Master", "price": 9900, "released": True},
    "mix_doctor": {"name": "SouqSound Mix Doctor", "price": 5900, "released": True},
    "room": {"name": "SouqSound Room", "price": 3900, "released": True},
    "vocal_styles": {"name": "SouqSound Vocal Styles", "price": 9900, "released": True},
    # instruments
    "keys": {"name": "SouqSound Keys", "price": 4900, "released": True},
    "beats": {"name": "SouqSound Beats", "price": 4900, "released": False},
    "strings": {"name": "SouqSound Strings", "price": 5900, "released": False},
    "chop": {"name": "SouqSound Chop", "price": 3900, "released": False},
    "synth": {"name": "SouqSound Synth", "price": 5900, "released": False},
    "pads": {"name": "SouqSound Pads", "price": 3900, "released": False},
}
BUNDLE = {"name": "SouqSound Bundle", "price": 19900, "plugins": list(PLUGINS)}
PRODUCTS = ("bundle", *PLUGINS)
FULL_ACCESS_PLANS = ("professional", "partner", "owner")
SE_PLANS = ("artist",)  # Master SE only
MAX_ACTIVATIONS = 3  # computers per licence


def product_price(product: str, souqsound: bool = False) -> int:
    cents = BUNDLE["price"] if product == "bundle" else PLUGINS[product]["price"]
    return discounted(cents) if souqsound else cents


def catalog() -> dict:
    return {"plugins": [{"id": k, "name": v["name"], "released": v["released"], "price_cents": v["price"],
                         "souqsound_price_cents": discounted(v["price"])} for k, v in PLUGINS.items()],
            "bundle": {"name": BUNDLE["name"], "price_cents": BUNDLE["price"],
                       "souqsound_price_cents": discounted(BUNDLE["price"]),
                       "separately_cents": sum(p["price"] for p in PLUGINS.values())},
            "included_in": {"bundle": list(FULL_ACCESS_PLANS[:2]), "master_se": list(SE_PLANS)},
            "max_activations": MAX_ACTIVATIONS, "souqsound_discount_pct": SOUQSOUND_DISCOUNT_PCT,
            "payments_open": billing.configured()}


def owned(user_id) -> set[str]:
    """Plugins bought for life."""
    rows = db.all_rows("select product from audiolab.plugin_purchases where user_id = %s", (user_id,))
    out: set[str] = set()
    for r in rows:
        out.update(BUNDLE["plugins"] if r["product"] == "bundle" else [r["product"]])
    return out


def entitlements(user_id) -> dict:
    """Per plugin: 'lifetime', 'subscription', 'se' (Master SE through Artist) or None."""
    p = billing.user_plan(user_id)
    active = p["plan"] == "owner" or (p["status"] in ACTIVE_STATUSES)
    full = active and p["plan"] in FULL_ACCESS_PLANS
    se = active and p["plan"] in SE_PLANS
    mine = owned(user_id)
    access = {}
    for k in PLUGINS:
        if k in mine:
            access[k] = "lifetime"
        elif full:
            access[k] = "subscription"
        elif se and k == "master":
            access[k] = "se"
        else:
            access[k] = None
    return {"plan": p["plan"], "access": access,
            "subscription_until": p["current_period_end"] if (full or se) and p["plan"] != "owner" else None}


def checkout(user, product: str, member_code: str | None) -> str:
    if not billing.configured():
        raise BillingError(503, "billing_unavailable", "Le paiement en ligne n’est pas encore ouvert.")
    if product not in PRODUCTS:
        raise BillingError(422, "invalid_product", "Unknown product.")
    if product != "bundle" and not PLUGINS[product]["released"]:
        raise BillingError(409, "not_released", "Ce plugin n’est pas encore sorti : il est inclus dans le bundle dès sa sortie.")
    mine = owned(user.id)
    wanted = BUNDLE["plugins"] if product == "bundle" else [product]
    if all(w in mine for w in wanted):
        raise BillingError(409, "already_owned", "Tu possèdes déjà ce plugin à vie.")
    souqsound = bool((member_code or "").strip())
    if souqsound and not billing.member_code_ok(member_code):
        raise BillingError(403, "member_code", "Ce code client Souqsound n’est pas valide.")
    s = billing.get_settings()
    name = BUNDLE["name"] if product == "bundle" else PLUGINS[product]["name"]
    meta = {"kind": "plugin_purchase", "user_id": str(user.id), "product": product,
            "souqsound_client": "1" if souqsound else "0"}
    data = {
        "mode": "payment",
        "customer": billing._customer(user),
        "client_reference_id": str(user.id),
        "line_items[0][quantity]": "1",
        "line_items[0][price_data][currency]": "eur",
        "line_items[0][price_data][unit_amount]": str(product_price(product, souqsound)),
        "line_items[0][price_data][tax_behavior]": "inclusive",
        "line_items[0][price_data][product_data][name]": f"{name} · licence à vie"
                                                       + (f" (client Souqsound -{SOUQSOUND_DISCOUNT_PCT} %)" if souqsound else ""),
        "success_url": f"{s.app_url}/downloads?purchase=success",
        "cancel_url": f"{s.app_url}/downloads?purchase=cancelled",
        "allow_promotion_codes": "false",
        "billing_address_collection": "required",
        "tax_id_collection[enabled]": "true",
        "customer_update[address]": "auto",
        "customer_update[name]": "auto",
        "invoice_creation[enabled]": "true",
    }
    if s.vat_france:
        data["line_items[0][dynamic_tax_rates][0]"] = billing._vat_fr_rate()
    for k, v in meta.items():
        data[f"metadata[{k}]"] = v
        data[f"payment_intent_data[metadata][{k}]"] = v
    return billing._stripe("POST", "/checkout/sessions", data)["url"]


def apply_checkout(session: dict) -> str | None:
    """checkout.session.completed for a lifetime purchase: records it once it is paid."""
    meta = session.get("metadata") or {}
    uid = meta.get("user_id") or session.get("client_reference_id")
    product = meta.get("product")
    if not uid or product not in PRODUCTS or session.get("payment_status") != "paid":
        return None
    db.execute("""insert into audiolab.plugin_purchases (user_id, product, stripe_session_id, amount_cents, souqsound_client)
                  values (%s, %s, %s, %s, %s) on conflict (stripe_session_id) do nothing""",
               (uid, product, session.get("id"), session.get("amount_total"), meta.get("souqsound_client") == "1"))
    return str(uid)


# ------------------------------------------------------------------ downloads
# installers: .exe (Windows, choice of VST3 folder) and .pkg (macOS, VST3 and/or AU);
# the first releases (up to 0.1.0.28) were zips
INSTALLERS = {"windows": ("SouqSound-Plugins-{v}-Windows.exe", "SouqSound-Plugins-{v}-Windows.zip"),
              "macos": ("SouqSound-Plugins-{v}-macOS.pkg", "SouqSound-Plugins-{v}-macOS.zip")}


def downloads(user_id, storage, version: str | None) -> dict:
    """Signed links to the installers, for anyone who has access to at least one plugin.
    Installers are uploaded to storage under plugins/releases/<version>/."""
    ent = entitlements(user_id)
    allowed = any(ent["access"].values())
    out = {}
    for os_name, patterns in INSTALLERS.items():
        name, key, ready = None, None, False
        for pattern in patterns:
            name = pattern.format(v=version)
            key = f"plugins/releases/{version}/{name}" if version else None
            ready = bool(key) and storage.exists(key)
            if ready:
                break
        out[os_name] = {"available": ready, "version": version if ready else None,
                        "url": storage.presign_get(key, download_name=name) if ready and allowed else None}
    return {"allowed": allowed, "installers": out}
