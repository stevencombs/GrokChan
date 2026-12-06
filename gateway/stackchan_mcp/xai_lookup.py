# SPDX-License-Identifier: MIT
"""Spoken answers from the xAI Responses API when the desktop relay is down.

Voice stays on the signed-in Grok Bot session. This module is used only for a
``send_task`` the desktop channel cannot accept. It is off unless ``XAI_API_KEY``
is set. Set ``STACKCHAN_XAI_LOOKUP=0`` to keep the old refusal.

The key is sent only to ``https://api.x.ai``. Requests are not stored on the
server (``store: false``). The key, request text, and response body are not logged.
"""

from __future__ import annotations

import logging
import os
import re

import httpx

logger = logging.getLogger(__name__)

_API_URL = "https://api.x.ai/v1/responses"
_DEFAULT_MODEL = "grok-4.7"
_MAX_REQUEST_CHARS = 4000
_MAX_SPOKEN_CHARS = 480
_TIMEOUT_S = 45.0

_SYSTEM = (
    "Answer for a small robot that will read your reply aloud. "
    "Use one or two short sentences. No markdown, lists, or URLs. "
    "If the request needs the user's computer, such as opening an app, "
    "clicking, typing, or sending a message from their machine, say that "
    "the computer side is not connected right now. "
    "If it is a question about the world, look it up and answer it."
)

_LOOKUP_FAILED = "I couldn't look that up just now. Please try again in a moment."


def enabled() -> bool:
    """True when a key is set and the lookup has not been switched off."""
    flag = os.environ.get("STACKCHAN_XAI_LOOKUP", "").strip().lower()
    if flag in {"0", "false", "no", "off"}:
        return False
    return bool(os.environ.get("XAI_API_KEY", "").strip())


def _model() -> str:
    raw = os.environ.get("STACKCHAN_XAI_MODEL", "").strip()
    if re.fullmatch(r"[A-Za-z0-9._-]{1,64}", raw):
        return raw
    return _DEFAULT_MODEL


def _timezone() -> str:
    explicit = os.environ.get("STACKCHAN_XAI_TIMEZONE", "").strip()
    if explicit:
        return explicit
    try:
        target = os.path.realpath("/etc/localtime")
    except OSError:
        return ""
    marker = "/zoneinfo/"
    if marker not in target:
        return ""
    zone = target.split(marker, 1)[1]
    return zone if re.fullmatch(r"[A-Za-z0-9_+/-]{1,64}", zone) else ""


def _user_location() -> dict | None:
    fields = {
        "country": os.environ.get("STACKCHAN_XAI_COUNTRY", "").strip(),
        "region": os.environ.get("STACKCHAN_XAI_REGION", "").strip(),
        "city": os.environ.get("STACKCHAN_XAI_CITY", "").strip(),
        "timezone": _timezone(),
    }
    fields = {key: value for key, value in fields.items() if value}
    if not fields:
        return None
    return {"type": "approximate", **fields}


def _request_body(question: str) -> dict:
    tool: dict = {"type": "web_search"}
    location = _user_location()
    if location is not None:
        tool["user_location"] = location
    return {
        "model": _model(),
        "store": False,
        "input": [
            {"role": "system", "content": _SYSTEM},
            {"role": "user", "content": question[:_MAX_REQUEST_CHARS]},
        ],
        "tools": [tool],
    }


def _output_text(payload: object) -> str:
    if not isinstance(payload, dict):
        return ""
    direct = payload.get("output_text")
    if isinstance(direct, str) and direct.strip():
        return direct.strip()
    parts: list[str] = []
    output = payload.get("output")
    if not isinstance(output, list):
        return ""
    for item in output:
        if not isinstance(item, dict) or item.get("type") != "message":
            continue
        content = item.get("content")
        if isinstance(content, str):
            parts.append(content)
            continue
        if not isinstance(content, list):
            continue
        for block in content:
            if not isinstance(block, dict):
                continue
            if block.get("type") not in {"output_text", "text"}:
                continue
            text = block.get("text")
            if isinstance(text, str):
                parts.append(text)
    return "\n".join(part.strip() for part in parts if part and part.strip()).strip()


def _spoken(text: str) -> str:
    collapsed = " ".join(text.split())
    if len(collapsed) <= _MAX_SPOKEN_CHARS:
        return collapsed
    cut = collapsed[:_MAX_SPOKEN_CHARS]
    for separator in (". ", "? ", "! "):
        index = cut.rfind(separator)
        if index >= 80:
            return cut[: index + 1]
    return cut.rstrip() + "."


def _failed() -> dict:
    return {"spoken": _LOOKUP_FAILED}


async def lookup_for_voice(request: str) -> dict | None:
    """Return a tool result the robot can read, or None when lookup is off.

    A configured key that fails still returns spoken text, so the voice model
    reads that sentence instead of inventing a desktop-relay story.
    """
    if not enabled():
        return None
    question = request.strip()
    if not question:
        return None
    key = os.environ.get("XAI_API_KEY", "").strip()
    try:
        async with httpx.AsyncClient(timeout=_TIMEOUT_S, follow_redirects=False) as client:
            response = await client.post(
                _API_URL,
                headers={
                    "Authorization": "Bearer " + key,
                    "Content-Type": "application/json",
                },
                json=_request_body(question),
            )
    except httpx.HTTPError:
        logger.warning("xAI lookup failed status=transport")
        return _failed()
    if response.status_code != 200:
        logger.warning("xAI lookup failed status=%s", response.status_code)
        return _failed()
    try:
        payload = response.json()
    except ValueError:
        logger.warning("xAI lookup failed status=invalid_json")
        return _failed()
    text = _output_text(payload)
    if not text:
        logger.warning("xAI lookup failed status=empty")
        return _failed()
    spoken = _spoken(text)
    logger.info("xAI lookup ok chars=%d", len(spoken))
    return {"relay": "accepted", "spoken": spoken}
