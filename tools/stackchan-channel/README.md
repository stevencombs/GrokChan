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
| `say(text)` | Speak. `text` must be hiragana (jtts does not turn kanji into a reading) |
| `set_expression(expression)` | `neutral` / `idle` / `happy` / `sad` / `angry` / `doubt` / `sleepy` / `listening` / `thinking` / `excited` / `curious` / `confused` / `surprised` / `dizzy` / `affection` / `bored` |
| `set_balloon(text, hold_ms?)` | Show text in the balloon under the avatar |
| `get_state()` | Firmware version, IP, Wi-Fi, battery, and board type, as JSON |

## Push events (phase 2 and later)

A way to tell Claude about something that happened on the device. On startup the adapter opens `GET /mcp/events` as a long-poll (SSE) and keeps it open. The firmware pushes events as `text/event-stream`. The adapter forwards each one to Claude as an MCP `notifications/claude/channel/event`.

| event | example data | when it fires |
|---|---|---|
| `boot` | `{"firmware":"v0.5.2","ip":"192.168.1.42","board":0}` | Once, right after Wi-Fi gets an IP |
| `touch` | `{"direction":"front_to_back"}` | A stroke on the head capacitive touch finished, front to back or back to front |
| `say_done` | `{}` | Playback of the text passed to `say` has physically finished (after the speaker queue drains) |
| `conversation_state` | `{"state":"listening"}` | The conversation backend changed state (`disabled` / `waiting_wifi` / `connecting` / `listening` / `talking` / `yielded` / `reconnecting` / `error`) |

On the wire this is ordinary SSE: `event: <type>\ndata: {…}\n\n`. A `: keepalive` comment frame every 15 seconds keeps a Cloudflare Tunnel from closing the idle connection. On disconnect the adapter reconnects with exponential backoff (1 s up to 30 s).

## Setup

### 1. On the Stack-chan firmware

Set a bearer token in `sdkconfig.defaults.local` (gitignored):
```
CONFIG_MCP_API_TOKEN="about 32 random letters and digits"
```
An empty string disables every `/mcp/*` route with 404.

Flash with `make build flash`.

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

`STACKCHAN_TOKEN` must match the firmware's `CONFIG_MCP_API_TOKEN` exactly.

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

# /mcp/say — speak (text/plain body; hiragana only)
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     --data-binary @greeting.txt \
     https://stackchan.user.example.com/mcp/say

# /mcp/expression
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     -d "happy" \
     https://stackchan.user.example.com/mcp/expression

# /mcp/balloon (hold_ms is a query parameter)
curl -X POST -H "Authorization: Bearer $STACKCHAN_TOKEN" \
     -d "Hello!" \
     "https://stackchan.user.example.com/mcp/balloon?hold_ms=3000"
```

`greeting.txt` is a text file of hiragana. The on-device engine does not convert kanji into a reading.

### Through Claude Code

After `claude --dangerously-load-development-channels server:stackchan`, in the terminal:
```
> Ask Stack-chan to say a short greeting in hiragana
```
Claude calls `mcp__stackchan__say` with hiragana text and the robot speaks.

## Errors you should expect

| Status | Cause / what to do |
|---|---|
| `HTTP 404` | `CONFIG_MCP_API_TOKEN` is empty, so the firmware disabled the API. Set it in `sdkconfig.defaults.local` and rebuild |
| `HTTP 401` | `STACKCHAN_TOKEN` does not match. Compare the adapter env with the firmware Kconfig |
| `HTTP 503 service unavailable: ... sink not registered` | The firmware is still starting (right after boot). Wait until `app_main` runs `set_mcp_*_sink` |
| `fetch error: ENOTFOUND` | The Cloudflare Tunnel is down, or DNS has not propagated |
| Nothing is spoken (`say` returns 200 but there is no sound) | Another clip is playing, or the ECHO BASE is not connected (AtomS3R) |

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

## Limits

- **No text-to-reading conversion for kanji.** jtts cannot read a string that mixes in kanji. Claude is already told, in `instructions`, to use hiragana
- **Back-to-back `say` calls are only roughly serialized.** If two `say` calls arrive in a row, the second worker blocks waiting for the speaker to go idle. A long burst grows the task heap. That is accepted for now
- **`notifications/claude/channel/event` is experimental.** Claude Code Channels are a research preview. The schema may change. If events stop showing up, look at the method name in the adapter
- **The bearer token is Kconfig.** It cannot be changed from the BLE or Wi-Fi settings UI. NVS storage is planned for phase 3
