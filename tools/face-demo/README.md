<!--
SPDX-FileCopyrightText: 2026 sefuzhou770801-hub
SPDX-License-Identifier: BSL-1.0
-->

# Face demo scripts

Two small zsh scripts that drive the robot's face over the firmware's own HTTP API (`/mcp/expression`, `/mcp/balloon`, `/mcp/state`). They do not need the gateway or Grok Bot. The optional Gemini-to-Grok Bot hand-off (the forwarding service that used to live here as `gbot_http_proxy.py`) is now part of the gateway: see [gateway/README.md](../../gateway/README.md#optional-grok-bot-hand-off) and [docs/architecture.md](../../docs/architecture.md).

Both scripts need the robot on the same network and an MCP token set in the BLE settings page (Maintenance tab, section "Claude Code Channel (MCP)").

| Script | What it does | Needs |
|---|---|---|
| `task-demo` | Gives a real task to the `grok` CLI; the robot shows a thinking face while it works, then an excited face and a speech balloon with the result | zsh, curl, the `grok` CLI on `PATH` |
| `groki-face` | Remote control for filming: switch expressions with one key, play a preset sequence, or send a balloon | zsh, curl, `dns-sd` (macOS) |

## task-demo

```sh
GROKI_HOST=<robot LAN address> GROKI_TOKEN=<MCP token> \
  ./tools/face-demo/task-demo "count the TODOs in this repository"
```

`GROKI_CWD` sets the task's working directory (default: current directory). The script exits with an error when `GROKI_HOST`, `GROKI_TOKEN` or `grok` is missing.

## groki-face

Settings come from the environment, or from `~/.config/groki/env` (one `KEY=VALUE` per line, never committed):

```
GROKI_HOST=stackchan-XXXXXX.local
GROKI_TOKEN=<MCP_TOKEN>
```

`GROKI_HOST` is optional: the script looks up the first `stackchan-*.local` with `dns-sd` (3 second timeout). `GROKI_TOKEN` is required. On start it calls `GET /mcp/state` and prints the robot's IP and firmware version.

```sh
./tools/face-demo/groki-face happy                   # one expression
./tools/face-demo/groki-face                         # interactive keys, q quits
./tools/face-demo/groki-face play demo               # built-in sequence
./tools/face-demo/groki-face balloon "<text>" 3000   # speech balloon for 3 s
```

| Key | Expression | Key | Expression |
|---|---|---|---|
| `1` | neutral | `2` | happy |
| `3` | sad | `4` | angry |
| `5` | doubt | `6` | sleepy |
| `7` | listening | `8` | thinking |
| `9` | excited | `0` | curious |
| `c` | confused | `s` | surprised |
| `d` | dizzy | `a` | affection |
| `b` | bored | `i` | idle |
| `q` | quit | | |

The `demo` sequence: sleepy 3 s, surprised 1 s, happy 2 s, listening 2 s, thinking 2 s, excited 2 s, then happy / angry / sad / confused / dizzy for 0.6 s each, affection 3 s, bored 2 s, and it stays on sleepy. Add a sequence by adding an entry to `GROKI_SEGMENTS` in the script. A request that does not return 200 prints one red line; interactive mode keeps running.
