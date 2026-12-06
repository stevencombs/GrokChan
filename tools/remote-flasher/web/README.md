<!--
SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
SPDX-License-Identifier: BSL-1.0
-->

# stackchan remote flasher — browser side

The front end that flashes a board (CoreS3) with **WebSerial and esptool-js** from a browser on the far side of a VPN. It connects to the relay server on the host (owned by another agent) over a WebSocket. The binaries to write are pushed from that server.

This directory (`tools/remote-flasher/web/`) is only the browser side. The server implementation is expected to live in another directory under `tools/remote-flasher/`.

## Build

```sh
cd tools/remote-flasher/web
bun install
bun run build
```

`bun run build` bundles `src/esptool-entry.js` into `esptool-bundle.js` (an IIFE, minified) and publishes `window.EsptoolJS = { ESPLoader, Transport }`. The build output is not committed (it is gitignored; if you ship it, add it by hand).

Dependencies:

- `esptool-js` (Espressif's own package: https://github.com/espressif/esptool-js)
- At runtime it does not touch any external CDN. It works fully offline.

## Running it

Serve `index.html` and `esptool-bundle.js` from the same origin. The relay server is expected to serve HTTP as well (for example `index.html` at `http://localhost:8080/` and the WebSocket at `ws://localhost:8080/ws`).

To check it locally:

```sh
cd tools/remote-flasher/web
python3 -m http.server 8080
# open http://localhost:8080/ in a browser
```

## Requirements

- **Browser**: one with the WebSerial API (a current Chromium browser such as Chrome, Edge, or Opera). Firefox and Safari are not supported, and the page shows an error banner on startup.
- **HTTPS or localhost**: WebSerial only works in a secure context.
  - For real use (a remote browser over a VPN), serve HTTPS. A self-signed certificate is fine.
  - During development, `http://localhost:*` and `http://127.0.0.1:*` are allowed.
- **Serial permission in the OS**: on Linux, join the `dialout` group (or check permission in `chrome://device-log`). Windows and macOS work with the defaults.

## Usage

1. Open the page. A browser without WebSerial shows a red banner and stops.
2. Press **Choose serial port** and pick the USB-CDC device (the CoreS3).
   - The page runs `ESPLoader.main()` and writes the detected chip into the "ESP chip" setting.
   - If sync fails, hold BOOT, press EN/RST, and pick the port again (the log says so).
3. Press **Connect** to open the WebSocket. The page sends `hello` and introduces itself to the relay server.
4. When a `flash_request` JSON message arrives, followed by one binary frame per section, the page calls `ESPLoader.writeFlash()` once everything is in hand and reports progress with `progress` messages. It sends `done` when the write finishes.
5. **Reset** can be pressed at any time. It toggles DTR/RTS and reboots.
6. **Disconnect** closes the WebSocket. An explicit disconnect does not reconnect. Any other drop reconnects after 5 seconds.

## Protocol

`tools/remote-flasher/PROTOCOL.md` is the **spec**. This UI follows it:

- `progress.section` is the **section name (`flash_request.sections[i].name`)**, not an index.
- `hello` does not include `chip` (the relay server decides that).
- On `superseded`, do not reconnect. Close the WebSocket quietly.
- If a `flash_request` arrives before WebSerial has a port, reply at once with `done {success:false, error:"no serial port"}`.

The server's default WebSocket is `ws://<host>:8765/ws`. The "server WebSocket URL" field in `index.html` starts as the current page origin plus `/ws`, so if the relay server is on another port, edit the field.

## Troubleshooting

| What you see | What to do |
|---|---|
| A red banner on startup, "WebSerial API is not supported" | Use Chrome or Edge |
| `requestPort` fails with a cancel error | A device has to be chosen in the dialog (a user gesture is required) |
| `ESPLoader.main()` fails | Hold BOOT, press EN/RST, then choose the serial port again |
| The WebSocket closes immediately | Check the server URL, TLS, and auth. Edit `ws-url` and press Connect again |
| The monitor shows garbage after a flash | The baud is still the write speed (460800). Press Reset; the default returns to 115200 |

## Known limits

- Support for chips other than ESP32-S3 depends on the `chip` value from the relay server. The browser trusts esptool-js auto-detection.
- Writes in one session are assumed to run one at a time (a `busy` response rejects a second request).
- There is no timeout while receiving the binary frames of a `flash_request`. The relay server owns timeout and retry.
