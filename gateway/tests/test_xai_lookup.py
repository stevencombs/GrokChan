# SPDX-License-Identifier: MIT
import json

import httpx
import pytest

from stackchan_mcp import xai_lookup


def test_disabled_without_a_key(monkeypatch):
    monkeypatch.delenv("XAI_API_KEY", raising=False)
    assert xai_lookup.enabled() is False


def test_disabled_by_flag_even_with_a_key(monkeypatch):
    monkeypatch.setenv("XAI_API_KEY", "test-key")
    monkeypatch.setenv("STACKCHAN_XAI_LOOKUP", "0")
    assert xai_lookup.enabled() is False


def test_output_text_reads_message_blocks():
    payload = {
        "output": [
            {"type": "web_search_call"},
            {
                "type": "message",
                "content": [{"type": "output_text", "text": " It is 70 and clear. "}],
            },
        ]
    }
    assert xai_lookup._output_text(payload) == "It is 70 and clear."
    assert xai_lookup._output_text({"output_text": " Direct. "}) == "Direct."


def test_spoken_stops_at_a_sentence():
    text = ("It is sunny. " * 80).strip()
    spoken = xai_lookup._spoken(text)
    assert len(spoken) <= xai_lookup._MAX_SPOKEN_CHARS
    assert spoken.endswith(".")


@pytest.mark.asyncio
async def test_lookup_posts_web_search_and_returns_spoken(monkeypatch):
    monkeypatch.setenv("XAI_API_KEY", "test-key")
    monkeypatch.setenv("STACKCHAN_XAI_CITY", "Austin")
    monkeypatch.setenv("STACKCHAN_XAI_REGION", "Texas")
    monkeypatch.setenv("STACKCHAN_XAI_COUNTRY", "US")
    monkeypatch.setenv("STACKCHAN_XAI_TIMEZONE", "America/Chicago")
    captured = {}

    class FakeResponse:
        status_code = 200

        def json(self):
            return {"output_text": "It is 70 and clear."}

    class FakeClient:
        def __init__(self, *args, **kwargs):
            captured["client"] = kwargs

        async def __aenter__(self):
            return self

        async def __aexit__(self, *args):
            return False

        async def post(self, url, headers, json):
            captured["url"] = url
            captured["headers"] = headers
            captured["json"] = json
            return FakeResponse()

    monkeypatch.setattr(xai_lookup.httpx, "AsyncClient", FakeClient)
    result = await xai_lookup.lookup_for_voice("  what's the weather  ")
    assert result == {"relay": "accepted", "spoken": "It is 70 and clear."}
    assert captured["url"] == "https://api.x.ai/v1/responses"
    assert captured["headers"]["Authorization"] == "Bearer test-key"
    assert captured["client"]["follow_redirects"] is False
    body = captured["json"]
    assert body["model"] == "grok-4.7"
    assert body["store"] is False
    assert body["input"][1]["content"] == "what's the weather"
    assert body["tools"] == [
        {
            "type": "web_search",
            "user_location": {
                "type": "approximate",
                "country": "US",
                "region": "Texas",
                "city": "Austin",
                "timezone": "America/Chicago",
            },
        }
    ]


@pytest.mark.asyncio
async def test_lookup_failure_is_a_short_spoken_sentence(monkeypatch):
    monkeypatch.setenv("XAI_API_KEY", "test-key")

    def raise_transport(*args, **kwargs):
        raise httpx.ConnectError("down")

    monkeypatch.setattr(xai_lookup.httpx, "AsyncClient", raise_transport)
    result = await xai_lookup.lookup_for_voice("weather")
    raw = json.dumps(result)
    assert result["spoken"].startswith("I couldn't look that up")
    assert "test-key" not in raw and "native_not_ready" not in raw


@pytest.mark.asyncio
async def test_lookup_without_a_key_does_not_call_the_api(monkeypatch):
    monkeypatch.delenv("XAI_API_KEY", raising=False)

    def fail(*args, **kwargs):
        raise AssertionError("API client should not be constructed")

    monkeypatch.setattr(xai_lookup.httpx, "AsyncClient", fail)
    assert await xai_lookup.lookup_for_voice("weather") is None
