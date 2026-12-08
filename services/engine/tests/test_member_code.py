"""Souqsound client codes: shared codes, and per-client codes confirmed by Souqsound."""
import dataclasses

import httpx
import pytest

from souqlab_server import billing
from souqlab_server.config import get_settings


def _cfg(**kw):
    base = {"member_codes": "SOUQ2026", "souqsound_verify_url": None, "souqsound_verify_secret": None}
    base.update(kw)
    return dataclasses.replace(get_settings(), **base)


@pytest.fixture
def verify(monkeypatch):
    cfg = _cfg(souqsound_verify_url="https://souqsound.test/api/audio-lab/verify-client", souqsound_verify_secret="sec")
    monkeypatch.setattr(billing, "get_settings", lambda: cfg)
    calls = []

    def answer(response):
        def fake(url, json=None, headers=None, timeout=None):
            calls.append((url, json, headers))
            if isinstance(response, Exception):
                raise response
            return response
        monkeypatch.setattr(billing.httpx, "post", fake)
    return calls, answer


def test_shared_code_needs_no_call(verify):
    calls, answer = verify
    answer(AssertionError("should not be called"))
    assert billing.member_code_ok(" souq2026 ")
    assert calls == []


def test_client_code_confirmed_by_souqsound(verify):
    calls, answer = verify
    answer(httpx.Response(200, json={"valid": True}))
    assert billing.member_code_ok("sqs-7k3m-qx9p")
    _, body, headers = calls[0]
    assert body == {"code": "SQS-7K3M-QX9P"} and headers["Authorization"] == "Bearer sec"


def test_client_code_refused(verify):
    _, answer = verify
    answer(httpx.Response(200, json={"valid": False}))
    assert not billing.member_code_ok("SQS-7K3M-QX9P")


def test_souqsound_unreachable_is_not_a_wrong_code(verify):
    _, answer = verify
    answer(httpx.ConnectError("down"))
    with pytest.raises(billing.BillingError) as e:
        billing.member_code_ok("SQS-7K3M-QX9P")
    assert e.value.status == 503


def test_without_verify_config_only_shared_codes(monkeypatch):
    monkeypatch.setattr(billing, "get_settings", lambda: _cfg())
    assert not billing.member_code_ok("SQS-7K3M-QX9P")
    assert not billing.member_code_ok("")


def test_non_ascii_code_is_refused_not_a_crash(verify):
    _, answer = verify
    answer(httpx.Response(200, json={"valid": False}))
    assert not billing.member_code_ok("سكس-١٢٣٤")
    assert not billing.member_code_ok("SQS-ÉÉÉÉ-0000")
