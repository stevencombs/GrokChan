# remote-flasher WebSocket protocol

The protocol spoken by the host server (`server/server.ts`) and the browser client (a separate agent's SPA that owns WebSerial and esptool-js).

WebSocket URL: `ws://<host>:<port>/ws` (default port `8765`).

There is **always exactly one** connection. When a second arrives, the server sends `{"type":"superseded"}` to the existing connection, closes it, and then adopts the new one.

Both ends use text frames for JSON and binary frames for raw bytes.

## Frame overview

| Direction | Frame | Use |
|---|---|---|
| host → browser | text JSON `flash_request` | Announces that N sections are about to be written |
| host → browser | binary | Section body (one section per frame, in the announced order) |
| host → browser | text JSON `reset` | Reset only |
| host → browser | text JSON `ping` | 15 s heartbeat |
| browser → host | text JSON `hello` | Introduction, sent right after connect |
| browser → host | text JSON `progress` | esptool-js progress, relayed |
| browser → host | text JSON `done` | Flash finished or failed |
| browser → host | text JSON `log` | esptool-js log lines, copied across |
| browser → host | text JSON `serial` | One line of the ESP serial monitor (fanned out to the `/monitor` SSE) |
| browser → host | text JSON `pong` | Heartbeat reply |

## host → browser

### `flash_request`
```json
{
  "type": "flash_request",
  "id": "<uuid>",
  "chip": "esp32s3",
  "baud": 460800,
  "erase": false,
  "sections": [
    {"name": "bootloader",      "offset": "0x0",     "size": 21456},
    {"name": "partition-table", "offset": "0x8000",  "size": 3072},
    {"name": "app",             "offset": "0x10000", "size": 1438720}
  ]
}
```

- `id`: UUID for this job. Always send it back on `progress` and `done`.
- `offset`: a hex string (with a `0x` prefix). Pass it to esptool-js as a number.
- `size`: byte count. After this message, the same number of binary frames arrive, in `sections` order.

### Binary frames (section bodies)
Right after `flash_request`, N binary frames arrive in the announced order. Each frame is one whole section. There is no chunking (adding it later would be an explicit protocol change).

### `reset`
```json
{ "type": "reset" }
```
Reset only, via RTS/DTR. Starting the esptool-js stub is optional.

### `ping`
```json
{ "type": "ping" }
```
Sent every 15 seconds. The browser replies with `pong`.

### `superseded`
```json
{ "type": "superseded" }
```
A newer connection arrived, so this one is closing. The browser may disconnect cleanly (for example the UI was opened in a new tab).

## browser → host

### `hello`
```json
{
  "type": "hello",
  "userAgent": "Mozilla/5.0 ...",
  "portInfo": { "usbVendorId": 12346, "usbProductId": 32769 }
}
```
Sent once, right after connect. `portInfo` is the result of `SerialPort.getInfo()`. The server still accepts the hello without it, but the status page will show the user agent.

### `progress`
```json
{
  "type": "progress",
  "id": "<uuid>",
  "section": "app",
  "written": 12345,
  "total": 1438720
}
```
Fired from the esptool-js write callback. `section` must match a `name` in `flash_request.sections`. `total` may be omitted, but the first progress for a section should include it.

### `done`
```json
{
  "type": "done",
  "id": "<uuid>",
  "success": true
}
```
On failure:
```json
{
  "type": "done",
  "id": "<uuid>",
  "success": false,
  "error": "MD5 mismatch on section 'app'"
}
```
A `done` whose `id` does not match (a late `done` from an old job, for example) is ignored by the server.

### `log`
```json
{
  "type": "log",
  "level": "info",
  "message": "Hard resetting via RTS pin..."
}
```
`level` is `info`, `warn`, or `error`. The server copies the line to stdout with a prefix. This is for debugging.

### `serial`
```json
{
  "type": "serial",
  "data": "I (12345) tag: hello from ESP"
}
```
While the monitor is running, the browser sends each log line it read from WebSerial **with CR/LF already stripped**. The server keeps a ring buffer of the last 200 lines and forwards each line to every `/monitor` SSE subscriber. Lines are cut at 4096 bytes (a line that is too long gets `…[truncated]` appended). A client that does not implement the monitor does not have to send these.

### `pong`
```json
{ "type": "pong" }
```

## Lifecycle

```
browser connect
       │
       │  ── hello ──>
       │
       │  <── ping ── (every 15 s)
       │  ── pong ──>
       │
   (POST /flash arrives at server)
       │  <── flash_request ──
       │  <── [binary section #0] ──
       │  <── [binary section #1] ──
       │  <── [binary section #2] ──
       │
       │  (browser drives esptool-js)
       │  ── progress (×N) ──>
       │  ── log (×N) ──>
       │
       │  ── done {success:true} ──>
       │
   (POST /reset arrives at server)
       │  <── reset ──
       │  (browser toggles DTR/RTS via WebSerial)
       │
browser disconnect
```

## `/monitor` SSE (HTTP)

Separate from the WebSocket. Any client that requests

```
GET /monitor
Accept: text/event-stream
```

first receives a comment frame `: monitor stream open` and a replay of the last 200 ring-buffer lines as `data: <line>\n\n`. After that, each line the browser pushes in a `serial` frame is delivered in the same form. Several subscribers at once are fine (fan-out). The subscription itself succeeds even when no browser is connected (nothing flows).

The CLI wrapper is `tools/remote-flasher/monitor-stream.sh`.

## Error handling (for the browser implementer)

- If a `flash_request` arrives while WebSerial has no port, or the port is closed, reply at once with `done {success:false, error:"no serial port"}`.
- If the WebSocket drops mid-flash, clean up esptool-js and close WebSerial. The server waits for a reconnect.
- If esptool-js throws on a transport error, send the detail in `log` and finish with `done {success:false, error:...}`. The server returns that to the curl caller over SSE.

## Versioning

This protocol is v1. If a change cannot stay backward compatible, `hello` and `flash_request` will gain `protocol: "v2"`. Today, the absence of that field means v1.
