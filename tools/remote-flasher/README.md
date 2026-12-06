<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# remote-flasher

A relay for flashing and monitoring an ESP32 on the host LAN (CoreS3, AtomS3R, and similar) from a development machine on the other side of a VPN (a remote Claude Code session, or CI).

```
[ remote dev / CI ]                    [ host (LAN) ]                 [ ESP32 ]
    flash-current-build.sh    POST       Bun server                   USB-CDC
    monitor-stream.sh    ─SSE/HTTP─▶   (server/server.ts)
                                            │
                                            │ WebSocket /ws
                                            ▼
                                       browser tab (Chrome)
                                       Web UI opened at /app/
                                       WebSerial + esptool-js  ──── flash / monitor
```

Three pieces:

| Role | Where | What it does |
|---|---|---|
| Host server | [server/](server/) | One Bun file. Serves `/flash`, `/reset`, `/monitor`, `/ws`, and `/app/*` |
| Browser UI | [web/](web/) | An SPA that talks to the board directly with WebSerial and esptool-js. The host serves it |
| CLI clients | [flash-current-build.sh](flash-current-build.sh) / [monitor-stream.sh](monitor-stream.sh) | curl wrappers for `/flash` and `/monitor`. Stand-ins for `idf.py flash` and `idf.py monitor` |

The WebSocket frame format is specified in [PROTOCOL.md](PROTOCOL.md).

---

## What you need

- On the host: **Bun 1.0+**, `curl`, and `jq`
- In the browser: a **browser with WebSerial** (Chrome, Edge, or another Chromium browser) and an OS that can see the ESP32 as USB-CDC
- WebSerial requires a secure context. `http://localhost` is allowed. For real use, reaching the host from across the VPN, serve it over HTTPS (a self-signed certificate is fine).

---

## First-time setup

Once, on the host:

```sh
# Bundle the web UI (esptool-js as an IIFE. Not committed)
cd tools/remote-flasher/web
bun install
bun run build      # writes esptool-bundle.js

# Server dependencies
cd ../server
bun install
```

---

## Usage — the usual flow

### 1. Start the server on the host

```sh
cd tools/remote-flasher/server
bun server.ts                      # PORT=8765 by default
# another port or bind address:
PORT=9000 HOST=0.0.0.0 bun server.ts
```

When it is up, `http://<host>:8765/` is a status page, `http://<host>:8765/app/` is the web UI, and `ws://<host>:8765/ws` is the WebSocket.

### 2. Open the web UI in a browser on the machine that has the ESP32 plugged in

```
http://<host>:8765/app/
```

(Use HTTPS when connecting remotely. Inside the VPN, `http://localhost:8765/app/` is fine.)

In the UI:
1. **Choose serial port.** Pick the USB-CDC device. `ESPLoader.main()` runs and identifies the chip.
2. **Connect.** The page sends `hello` to the host server over the WebSocket.
3. If you want the monitor, press **Start monitor** first. See [web/README.md](web/README.md).

Leave that browser tab open. Everything after this is done from the remote side with the CLI.

### 3. Flash from the remote machine

After the build, from a remote shell:

```sh
# POST bootloader, partition table, ota_data, and the app from build-cores3/
tools/remote-flasher/flash-current-build.sh \
    --url http://<host>:8765 \
    --build-dir build-cores3
```

- If you omit `--build-dir` it uses `build-cores3/`. For AtomS3R, pass `--build-dir build-atoms3r`.
- It parses `flasher_args.json` and collects sections, offsets, and binaries, so it follows whatever `make build` (`idf.py build`) produced.
- `--erase` erases the whole flash first. `--baud 921600` changes the speed.
- `REMOTE_FLASHER_URL` and `REMOTE_FLASHER_BAUD` set the same things.

Progress is an SSE stream on stderr. Exit codes:

| Value | Meaning |
|---|---|
| 0 | Flash succeeded |
| 1 | Usage or a local error (no `jq`, missing file, and so on) |
| 2 | The server returned something other than 2xx, or `done` never arrived |
| 3 | The server relayed `done` with `{success:false}` (the browser or esptool failed) |

### 4. Serial monitor from the remote machine

The equivalent of `idf.py monitor`:

```sh
tools/remote-flasher/monitor-stream.sh --url http://<host>:8765
```

- If **Start monitor** was not pressed in the browser UI, the stream is silent (you only see the `: monitor stream open` comment, then it sits there).
- The last 200 lines are replayed from a ring buffer. Subscribers are fanned out, so several tails at once are fine.
- `-t` prefixes each line with the host's local time.
- Ctrl+C exits.

### 5. Reset only

```sh
curl -X POST http://<host>:8765/reset
```

Same as the **Reset** button in the UI. It toggles DTR/RTS and reboots. Nothing else.

---

## Troubleshooting

| What you see | Cause / what to do |
|---|---|
| `flash-current-build.sh` exits with `HTTP 503` | No browser tab is connected (no `/ws` client). Open the tab and press Connect |
| `HTTP 409` | Another flash is already running. Watch progress in the server log |
| The script exits 2 because `done` never arrives | The 5 minute timeout, or the WebSocket dropped. Look at the esptool log in the tab's DevTools console |
| `monitor-stream.sh` stays silent | Start monitor was not pressed, or WebSerial never got the port |
| Garbage characters right after boot | The browser left the port at the flash baud, 460800. Reset in the UI returns it to 115200 |

More detail is in each subdirectory:

- Host server environment variables and raw curl examples: [server/README.md](server/README.md)
- Browser steps, the build, and browser requirements: [web/README.md](web/README.md)
- Exact WebSocket frames, for implementers: [PROTOCOL.md](PROTOCOL.md)

---

## Limits / known

- One browser client at a time. The later connection wins (the server sends `superseded` and drops the earlier one).
- One flash at a time.
- WebSerial needs a secure context (HTTPS or localhost).
- Chip detection is left to esptool-js. CoreS3 (ESP32-S3) and AtomS3R (ESP32-S3) are assumed to take the same path.
