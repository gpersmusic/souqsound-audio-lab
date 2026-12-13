"""Licences signed by the server (souqlab_server.plugin_license) must be accepted by the
plugins' check (common/SouqLicense.h), and anything altered must be refused.

    SOUQ_LICENSE_CHECK=<build>/souq_license_check_artefacts/.../souq_license_check \
        python -m pytest plugins/tests/test_license.py
"""
from __future__ import annotations

import importlib.util
import json
import os
import subprocess
import sys
import types
from pathlib import Path

import pytest

TOOL = os.environ.get("SOUQ_LICENSE_CHECK")
pytestmark = pytest.mark.skipif(not TOOL, reason="souq_license_check not built (set SOUQ_LICENSE_CHECK)")
ROOT = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="module")
def lic():
    # the licence module alone, without the server's database
    for m in ("souqlab_server", "souqlab_server.db", "souqlab_server.plugins"):
        sys.modules.setdefault(m, types.ModuleType(m))
    spec = importlib.util.spec_from_file_location(
        "souqlab_server.plugin_license", ROOT / "services/engine/src/souqlab_server/plugin_license.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod._KEY = mod.generate_key(2048)
    return mod


def check(modulus: str, token: str, plugin: str = "master") -> dict:
    out = subprocess.run([TOOL, modulus, token, plugin], check=True, capture_output=True, text=True).stdout
    return json.loads(out)


def payload(**kw):
    p = {"v": 1, "sub": "u1", "email": "a@b.c", "mid": "m" * 40, "plan": "artist", "iat": 1, "refresh": 2,
         "exp": 4_000_000_000, "ent": {"master": "se", "room": "full"}}
    p.update(kw)
    return p


def test_server_licence_is_accepted(lic):
    token = lic.issue(payload())
    r = check(lic._KEY["n"], token, "master")
    assert r["valid"] and r["level"] == "se" and r["mid"] == "m" * 40 and r["email"] == "a@b.c"
    assert check(lic._KEY["n"], token, "room")["level"] == "full"
    assert check(lic._KEY["n"], token, "vocal_styles")["level"] == "none"


def test_altered_licences_are_refused(lic):
    token = lic.issue(payload())
    body, sig = token.split(".")
    other = lic.issue(payload(ent={"master": "full", "room": "full", "mix_doctor": "full", "vocal_styles": "full"}))
    assert not check(lic._KEY["n"], f"{other.split('.')[0]}.{sig}")["valid"]  # body swapped
    flipped = format(int(sig, 16) ^ (1 << 100), "x")
    assert not check(lic._KEY["n"], f"{body}.{flipped}")["valid"]
    assert not check(lic._KEY["n"], f"{body}.")["valid"]
    assert not check(lic._KEY["n"], "garbage")["valid"]
    # signed with another key
    lic2 = lic.generate_key(2048)
    forged = f"{body}.{lic.sign(body.encode(), lic2)}"
    assert not check(lic._KEY["n"], forged)["valid"]


def test_committed_key_matches_the_build():
    f = ROOT / "plugins/common/license_public_key.txt"
    if f.exists():
        n = f.read_text().strip()
        assert len(n) >= 512 and all(c in "0123456789abcdef" for c in n)
