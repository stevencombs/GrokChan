<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# stackchan-channel — Claude Code Channel adapter for Stack-chan

A Bun TypeScript adapter that lets Claude Code **drive a Stack-chan** (the M5Stack desktop-robot firmware) **directly as MCP tools**.

It wraps the firmware's `/mcp/*` REST API ([components/wifi_config_service/http_handlers.cpp](../../components/wifi_config_service/http_handlers.cpp)) in a Claude Code Channel (`claude/channel`). Claude calls `mcp__stackchan__say` and the rest, this adapter forwards that to the Stack-chan HTTPS REST API, and the robot reacts immediately.

## Architecture

```
[Claude Code (anywhere)]                [home LAN]
   │ stdio MCP                       ┌──────────────────┐
   ▼                                 │ cloudflared      │
┌──────────────┐  HTTPS              │ stackchan.user.  │
│ stackchan-   │─── + Bearer ────────│ example.com      │
│ channel      │     (via tunnel)    │                  │
│ (this Bun)   │                     │ ↓ LAN HTTP       │
└──────────────┘                     │ Stack-chan       │
   │ subprocess                      │  esp_http_server │
   ▼                                 │  + /mcp/*        │
[claude]                             └──────────────────┘
```

## MCP tools

| Tool | Meaning |
|---|---|
| `say(text, expression?, speaker?)` | Speak English in the robot's xAI voice. `expression` is optional and uses the same names as `set_expression`. `speaker` is a log label only |
| `set_expression(expression)` | `neutral` / `idle` / `happy` / `sad` / `angry` / `doubt` / `sleepy` / `listening` / `thinking` / `excited` / `curious` / `confused` / `surprised` / `dizzy` / `affection` / `bored` |
| `set_balloon(text, hold_ms?)` | Show text in the balloon under the avatar |
| `get_state()` | Firmware version, IP, Wi-Fi, battery, and board type, as JSON |

## Push events (phase 2 and later)

A way to tell Claude about something that happened on the device. On startup the adapter opens `GET /mcp/events` as a long-poll (SSE) and keeps it open. The firmware pushes events as `text/event-stream`. The adapter forwards each one to Claude as an MCP `notifications/claude/channel/event`.

| event | example data | when it fires |
|---|---|---|
| `boot` | `{"firmware":"v0.5.2","ip":"192.168.1.42","board":0}` | Once, right after Wi-Fi gets an IP |
| `touch` | `{"direction":"front_to_back"}` | A stroke on the head capacitive touch finished, front to back or back to front |
| `say_done` | `{}` | Playback of the text passed to `say` has finished (the speaker queue drained). A line the session could not speak also emits `say_done` so a waiter is not left hanging |
| `conversation_state` | `{"state":"listening"}` | The conversation backend changed state (`disabled` / `waiting_wifi` / `connecting` / `listening` / `talking` / `yielded` / `reconnecting` / `error`) |

On the wire this is ordinary SSE: `event: <type>\ndata: {…}\n\n`. A `: keepalive` comment frame every 15 seconds keeps a Cloudflare Tunnel from closing the idle connection. On disconnect the adapter reconnects with exponential backoff (1 s up to 30 s).

## Setup

### 1. On the Stack-chan firmware

Open the robot's Wi-Fi settings page (Maintenance → **Claude Code Channel (MCP)**). The token field is masked. Generate a value, or paste one, then Apply. The page shows **Set** or **Not set**. The token is stored in NVS and applied immediately. It is write-only: the page never shows it again, and the firmware log records only `mcp token: set=yes` or `mcp token: set=no`.

Clear, then Apply, writes an empty token. With no token stored and no build-time default, every `/mcp/*` route answers 404.

A build can still ship `CONFIG_MCP_API_TOKEN` in `sdkconfig.defaults.local` (gitignored). That value is used only when the NVS token is empty:

```
CONFIG_MCP_API_TOKEN="about 32 random letters and digits"
```

### 2. Cloudflare Tunnel (publish the Stack-chan from a machine at home)

Install `cloudflared` on a machine that stays on and shares a LAN with the Stack-chan (a Mac mini, a Raspberry Pi, a NAS, and so on):

```bash
# Create a tunnel in the Zero Trust dashboard and download the credentials JSON
cloudflared tunnel create stackchan
cloudflared tunnel route dns stackchan stackchan.user.example.com

# Public hostname: stackchan.user.example.com → http://192.168.x.x:80
# (the Stack-chan's LAN IP)

cloudflared tunnel run stackchan
```

Run it under systemd, launchd, or Docker so it stays up.

### 3. On the Claude Code side

Install dependencies in `tools/stackchan-channel/`:
```bash
cd tools/stackchan-channel
bun install
```

Put `.mcp.json` at the project root (or add this to the one you already have):
```json
{
  "mcpServers": {
    "stackchan": {
      "command": "bun",
      "args": ["./tools/stackchan-channel/index.ts"],
      "env": {
        "STACKCHAN_URL": "https://stackchan.user.example.com",
        "STACKCHAN_TOKEN": "about 32 random letters and digits"
      }
    }
  }
}
```

`STACKCHAN_TOKEN` must match the token stored on the robot.

During the research preview, a channel you built yourself is not on the allowlist, so start with `--dangerously-load-development-channels`:
```bash
claude --dangerously-load-development-channels server:stackchan
```

## Checking that it works

### Hit the firmware without the channel adapter

```bash
# /mcp/state — read status
curl -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     https://stackchan.user.example.com/mcp/state

# /mcp/say — speak English. From a Mac on the same LAN, use the robot's
# address (http://stackchan-XXXXXX.local or the IP from GET /mcp/state).
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     -H "Content-Type: application/json" \
     -d '{"text":"Hello from Discord","expression":"happy","speaker":"retroBot"}' \
     "http://stackchan-XXXXXX.local/mcp/say"

# /mcp/expression
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     -d "happy" \
     https://stackchan.user.example.com/mcp/expression

# /mcp/balloon (hold_ms is a query parameter)
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     -d "Hello!" \
     "https://stackchan.user.example.com/mcp/balloon?hold_ms=3000"
```

A plain-text body still works when you do not need `expression` or `speaker`:

```bash
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     --data-binary 'Hello from the LAN' \
     "http://stackchan-XXXXXX.local/mcp/say"
```

An accepted English line is HTTP 202 with `{"ok":true,"engine":"xai","queued":true}`. The handler returns that as soon as the line is in the one-deep mailbox. It does not wait for the xAI websocket or for playback. `engine` is `jtts` and the status is 200 only when the text is kana and the xAI session is down.

### Through Claude Code

After `claude --dangerously-load-development-channels server:stackchan`, in the terminal:
```
> Ask Stack-chan to say hello
```
Claude calls `mcp__stackchan__say` with English text and the robot speaks in its xAI voice.

## Errors you should expect

| Status | Cause / what to do |
|---|---|
| `HTTP 404` | No bearer token is stored and `CONFIG_MCP_API_TOKEN` is empty, so the firmware disabled the API. Set the token on the Wi-Fi settings page |
| `HTTP 401` | `STACKCHAN_TOKEN` does not match the token on the robot |
| `HTTP 400` | Empty text, broken JSON, or an unknown `expression` name |
| `HTTP 409` | One scripted line is already waiting. Wait for `say_done`, then send the next |
| `HTTP 503` | `{"error":"voice session unavailable"}` — the xAI session is down and the text is not kana. `sink not registered` means the firmware is still starting |
| `fetch error: ENOTFOUND` | The Cloudflare Tunnel is down, or DNS has not propagated |
| Nothing is spoken (`say` returns 202 but there is no speech) | xAI could not open the session (no credits, no Wi-Fi). The robot still chirps, then the face shows doubt. A `say_done` still arrives. The firmware does not retry the socket |

## Files

- `index.ts` — main file (about 150 lines)
- `package.json`
- `README.md` (this file)

## Watching `/mcp/events` yourself (debug)

```bash
curl -N -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     https://stackchan.user.example.com/mcp/events
# right after boot:
# : stackchan mcp-events stream open
#
# event: boot
# data: {"firmware":"v0.5.2","ip":"192.168.1.42","board":0}
#
# event: conversation_state
# data: {"state":"waiting_wifi"}
#
# ... (after a stroke on the head)
# event: touch
# data: {"direction":"front_to_back"}
#
# : keepalive   (every 15 seconds)
```

Only one subscriber at a time. A new GET drops the previous long-lived connection (what you see if the adapter is started twice).

## Bridging a Discord bot

Phase 1 is the firmware API. A service such as Steven's retroBot runs on a computer on the same LAN and talks to the robot over Wi-Fi. USB is not involved, and this repository does not include that bridge yet.

The service holds the bearer token (the same value as the settings page). For each line the bot should speak:

1. `POST /mcp/say` with JSON `{"text":"...","expression":"happy","speaker":"retroBot"}` and `Authorization: Bearer <token>`. `speaker` shows up in the device log as a label. The spoken text is not logged.
2. On HTTP 202 `{"ok":true,"engine":"xai","queued":true}`, the line is queued. The HTTP call does not wait for speech. Keep the line's place until `say_done` arrives. The robot chirps and changes face before it opens xAI. A second line while this one is waiting is HTTP 409.
3. On HTTP 409, the one waiting slot is full. Hold the line and retry after `say_done`.
4. On HTTP 503, this firmware has no xAI client and the text is not kana. Kana text uses the on-device Japanese engine and the response is HTTP 200 `{"ok":true,"engine":"jtts","queued":false}`.

Events: one `GET /mcp/events` (SSE) per listener. A second GET replaces the first. The bridge wants `say_done` to know playback finished, and can also watch `conversation_state` (`listening` vs `talking`) if it wants to prefer a quiet moment. `expression` on the say body is applied with the same names as `POST /mcp/expression`, and only when the line is actually accepted.

The voice is the session voice the robot already uses (`eve` on the xAI speech session). The say path does not select a different voice. Audio, the mouth, and the speech LEDs follow the same playback path as a normal reply. Expect the 202 immediately, a local chirp, then about a network round trip before the first samples, then the length of the sentence. A say that arrives while the user is mid-sentence waits for that turn to finish, and still returns 202. If xAI cannot connect, the face shows doubt and `say_done` still fires. The firmware does not open the socket again until the next tap, power-button press, or `/mcp/say`. If the session accepts the line and no audio arrives within 15 seconds, `say_done` still fires.

```bash
# Mac on the LAN. Replace the host with the robot's mDNS name or IP.
export STACKCHAN_TOKEN='the token from the settings page'
curl -N -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     "http://stackchan-XXXXXX.local/mcp/events"
```

## Limits

- **English goes through the live xAI session.** The model is told to say the text verbatim. It can still drift. The request does not change the voice.
- **One waiting line.** A say during a conversation turn is queued. A further say returns 409 until `say_done`.
- **Kana fallback.** Hiragana or katakana is spoken by the on-device engine only when the xAI session is unavailable. Mixed Latin and kana, and kanji, need the xAI session.
- **Body size.** The POST body is at most 1024 bytes.
- **`notifications/claude/channel/event` is experimental.** Claude Code Channels are a research preview. The schema may change. If events stop showing up, look at the method name in the adapter
- **The bearer token lives in NVS.** Set it on the Wi-Fi settings page. `CONFIG_MCP_API_TOKEN` is only the fallback when NVS is empty. The value is never logged.
