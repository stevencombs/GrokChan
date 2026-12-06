# Groki Bot remote-flasher: host server

A host relay that lets a browser across a VPN own WebSerial and esptool-js, so a local `idf.py` wrapper can flash a board (CoreS3).

```
idf.py wrapper / curl  --POST /flash (multipart)-->  this server
                                                       | WebSocket /ws
                                                       v
                                               remote browser tab
                                               (WebSerial + esptool-js)
                                                       |
                                                       v
                                                 ESP32 (CoreS3)
```

The browser side (the SPA that runs esptool-js) is specified in `../PROTOCOL.md`.

## What you need

- Bun 1.0 or newer (`https://bun.sh/`)
- A host that something inside the VPN or tunnel can reach

## Start

```sh
cd tools/remote-flasher/server
bun install
bun server.ts        # or `bun start`
```

Environment variables:

| Variable | Default | Use |
|---|---|---|
| `PORT` | `8765` | Listen port |
| `HOST` | `0.0.0.0` | Bind address |

Opening `http://localhost:8765/` returns a status page with the browser connection state and curl examples.

## Endpoints

### `GET /`
A simple status HTML page.

### `GET /ws`
WebSocket for the browser client. **Only one** is accepted. If a second arrives, the server sends `{"type":"superseded"}` to the existing connection, closes it, and adopts the new one.

### `POST /flash`
`multipart/form-data`. Fields:

- `meta` (text, JSON):
  ```json
  {
    "chip": "esp32s3",
    "baud": 460800,
    "erase": false,
    "sections": [
      {"name": "bootloader",      "offset": "0x0"},
      {"name": "partition-table", "offset": "0x8000"},
      {"name": "app",             "offset": "0x10000"}
    ]
  }
  ```
- One **file part with the same field name** as each section. For the `meta` above, that is three file parts: `bootloader`, `partition-table`, and `app`.

The response is `text/event-stream` (chunked). It streams two kinds of events:

```
data: {"type":"progress","section":"app","written":12345,"total":40960}

data: {"type":"done","success":true}
```

When `done.success` is false, the `error` field carries the message. Timeout is 5 minutes.

No browser connected: `503`. A flash is already running: `409`. Multipart parse failed: `400`.

### `POST /reset`
Sends `{"type":"reset"}` to the browser so it resets over RTS/DTR through the esptool-js stub. The response is `{"ok":true}`.

## curl example

```sh
curl -N \
  -F 'meta={"chip":"esp32s3","baud":460800,"erase":false,"sections":[
       {"name":"bootloader","offset":"0x0"},
       {"name":"partition-table","offset":"0x8000"},
       {"name":"app","offset":"0x10000"}]};type=application/json' \
  -F 'bootloader=@build/bootloader/bootloader.bin' \
  -F 'partition-table=@build/partition_table/partition-table.bin' \
  -F 'app=@build/stackchan_idf.bin' \
  http://localhost:8765/flash
```

`-N` turns off curl's output buffering, which is what makes the SSE progress show up as it happens.

## URL on the browser side

This server does not serve the browser SPA. Open the built SPA prepared by the other agent (for example one hosted on GitHub Pages) and set this server's `ws://<host>:<port>/ws` as the WebSocket URL.

## Logs

Short lines on stdout:

- Connect and disconnect
- Flash start
- Progress per section, in 10% steps
- Done or failed

## Limits

- Only one flash runs at a time (exclusive).
- Only one browser is accepted (a second one kicks the first).
- If the WebSocket drops, a flash that was in progress fails immediately.
