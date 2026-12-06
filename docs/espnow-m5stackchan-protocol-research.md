# M5Stack official Stack-chan ESP-NOW protocol notes, and a compatible implementation

Written 2026-07-14. Untracked local research note.
Target repository: `github.com/m5stack/StackChan` (official firmware, remote, app, and server).

## 1. Protocol (confirmed)

### Payload (both directions, fixed 8 bytes, little-endian)
`firmware/main/apps/app_espnow_ctrl/app_espnow_ctrl.cpp` (`handle_received_data` / `handle_send_pose`):

| offset | type | field | range / meaning |
|---|---|---|---|
| 0 | u8 | target-id | 0 = broadcast, 1–254 = that receiver's Receiver ID |
| 1–2 | i16 LE | yaw-angle | -1280 to 1280 |
| 3–4 | i16 LE | pitch-angle | 0 to 900 |
| 5–6 | i16 LE | speed | 0 to 1000 (600 recommended; the sender hard-codes 800) |
| 7 | u8 | laser-enabled | 0 = off, 1 = on |

- Receiver: the packet is used only when `target_id` is 0 or equals its own `_receiver_id`. Then `motion.moveWithSpeed(yaw, pitch, speed)` and `setLaserEnabled(laser)`.
- Sender (a Stack-chan in the Sender role): every 50 ms it sends its current pose (`getCurrentYawAngle` / `getCurrentPitchAngle`, speed=800, laser=0). That is **pose mirroring between devices**.
- Angle units: the ranges (yaw ±1280, pitch 0–900) make **0.1 degrees** the best guess (yaw ±128.0°, pitch 0–90.0°). Strict compatibility needs the units inside M5Stack's `stackchan::motion` confirmed.

### Addressing and channel
- **The Wi-Fi channel (1–13) must match** on both sides. ESP-NOW only arrives on the same channel.
- The destination is split logically by the **payload target-id** (broadcast plus an id filter, not a unicast MAC).
- Role (Receiver / Sender), channel, and ID are chosen in the on-device menu (the startup and advanced pages in `app_espnow_ctrl.cpp`). A Receiver uses id 1–254. A Sender may use 0 for broadcast.

## 2. Transport (what compatibility depends on)

**Both sides use Espressif's `espnow` management component** (`espnow.h` / `espnow_storage.h` / `espnow_utils.h`). **They do not call raw `esp_now_send` / `esp_now_recv`.**

- Send: `espnow_send(ESPNOW_DATA_TYPE_DATA, ESPNOW_ADDR_BROADCAST, pkt, len, &frame_head, portMAX_DELAY)` with `frame_head = ESPNOW_FRAME_CONFIG_DEFAULT()`.
- Receive: `espnow_set_config_for_data_type(ESPNOW_DATA_TYPE_DATA, true, cb)`. The callback is given the **8-byte payload with the library header already stripped**.
- Wi-Fi is `WIFI_MODE_STA` plus `esp_wifi_set_channel(ch)` (locked once via promiscuous mode). It does not join an AP.
- Config (same for send and receive):
  ```
  forward_enable = false;            // do not add a multi-hop forward header (Arduino compatible)
  forward_switch_channel = false;
  send_retry_num = 5;
  receive_enable.forward = false;
  receive_enable.data = true;        // true on the receiver only (ordinary data receive)
  ```

**What that means for compatibility**: on the wire the frame is `[esp-now library frame][8-byte payload]`. A **raw `esp_now` implementation is likely incompatible** (no library header). A compatible port should **use the same `espressif/esp-now` component with the same settings**.
- The "Arduino compatible" comment in the source means "do not add a forward header". Whether a raw Arduino `esp_now` send interoperates (whether the library accepts a header-less packet as data) is **still something to check on hardware**.

## 3. A compatible port in stackchan-idf — feasibility and approach

### Feasibility: **it can be built** (medium amount of work). Wi-Fi exclusivity is a structural constraint.

- ESP-NOW assumes a **fixed channel and no AP association**, so it **cannot run at the same time** as the existing httpd settings server, the conversation WebSocket, or OTA. If the STA is associated to an AP on another channel, packets do not arrive. The natural shape, matching the official firmware, is a **dedicated operation mode** that does not start the settings server while ESP-NOW is active.
- **Append to `OperationMode`** (append-only contract): for example `EspNowReceiver = 4`, the value after the current `AsrLocal = 3`. The main role is Receiver (driven by another unit or a remote). Sender (publishing this unit's pose) is optional.
- **Servo mapping**: received yaw/pitch (assumed 0.1°) to degrees, then to stackchan-idf's SCS0009 (`deg = (raw - zero) * 5 / 16`, yaw zero 460, pitch zero 620, about 0.3125° per step). Reflect speed through `PathGenerator` (trapezoidal velocity). Clamp to the servo limits. If there is no laser GPIO, map laser to an LED or ignore it.
- **Provisioning**: httpd is not running in ESP-NOW mode, so channel and Receiver ID live in NVS and are set over **BLE (`config_service`) or ahead of time** (the official firmware uses an on-device menu). Add `espnow-channel`, `espnow-role`, and `espnow-id` to this repo's settings-redesign apply path.
- **New dependency**: the `espressif/esp-now` managed component (plus espnow_storage / utils). Confirm it works on ESP-IDF 5.5 and does not fight the existing Wi-Fi / netif init (esp-now touches Wi-Fi itself).

### Suggested steps
1. Add `espressif/esp-now` to `idf_component.yml` and do a minimal send/receive proof of concept (8-byte packets).
2. New `OperationMode` values (`EspNowReceiver`, and Sender if wanted). In ESP-NOW mode, do not start the settings server or conversation.
3. On receive, hand yaw/pitch/speed to `servo_task` (existing `SharedState.servo.target_*` plus `speed_override`).
4. Match servo angle units (confirm 0.1° from M5Stack motion, by measurement or docs).
5. Add channel, role, and ID to `config_service` (BLE).
6. On hardware: drive it from the official M5Stack remote (or an official Stack-chan in Sender mode) and confirm interoperability.

### Main risks / still open
- **[medium]** `esp-now` library compatibility with ESP-IDF 5.5, and a clash with Wi-Fi init (do not initialize netif twice).
- **[medium]** Angle units (the 0.1° guess). If it is wrong the head still moves, but range and direction will not match.
- **[low]** Laser (GPIO2) has no matching function on CoreS3, so remap or ignore it.
- **[low]** Raw Arduino interoperability (if needed, measure whether the library header is present).

## This implementation (Phase C, 2026-07-22) — done, checked on hardware

Shipped as `OperationMode::EspNowRemote = 4` (append-only). The head is driven remotely, compatible with the official remote's receive path.

- **New component `components/espnow_remote/`**: fixed Wi-Fi channel (no AP) plus `espressif/esp-now`, receiving the 8-byte pose. The `PoseHandler` callback runs only when `target-id` is 0 or matches this unit's `receiver_id`. The API does not depend on `main`'s `SharedState`.
- **Settings**: `espnow-channel` (1–13) and `espnow-receiver-id` (1–254) were added to the settings registry (Staged, NVS keys `enow_ch` / `enow_id`). The `operation-mode` upper bound was extended to `EspNowRemote` (validation on HTTP `/api/settings`, `/api/operation-mode`, and GATT).
- **`app_main` branch**: in `espnow_mode` it does not start `wifi_start`, httpd, conversation, wifi audio, mic lip-sync, voice loading, or the boot event. Servo power and the servo task start as usual, and the receive handler writes `SharedState.servo.target_*` and `speed_override`. `demo_loop` suppresses idle head motion (random poses and the petting wobble) when `external_servo_control` is set.
- **Servo mapping**: received yaw/pitch (raw 0.1° values) divided by 10 to degrees, clamped by `servo_limits`, then followed by the servo task on a trapezoidal profile. Speed passes through as the goal speed (clamped to 0–1023). Laser has no GPIO on CoreS3 and is ignored for now (logged only).
- **Kconfig**: `CONFIG_STACKCHAN_ESPNOW_REMOTE_ENABLED` (default y). Turning it off drops the esp-now dependency and this mode from a slim build. Inclusion in the choice list goes through `operation_mode_count` / `next_operation_mode` so there is no hole.

### On-device check (CoreS3 = ttyACM0, AtomS3 Lite bridge = ttyACM1)

There was no second official unit, so an AtomS3 Lite ran a PC-to-ESP-NOW bridge firmware (`~/repos/espnow-stackchan-bridge`) and sent official-compatible packets:
- CoreS3 booted at `operation_mode=4 (espnow=1)`, skipped httpd, and logged `espnow-rx: listening ... channel 1 (id 1)` with no crash.
- A sweep from the bridge was received. CoreS3 logged `espnow pose: yaw=157 ... -> 15.7 deg` and similar lines, so the 0.1°-to-degree mapping was exact. Pitch showed `-114 -> -10.0` (limits clamp). RSSI was about −32 to −35 dBm. The head followed the sweep.
- Other modes (ASR and the rest) still boot as before.
- **Provisioning path**: httpd is absent while ESP-NOW mode is active, so set channel, id, and operation mode from another mode via `/api/settings` plus `/api/apply` (reboot), or from BLE / the on-device UI, then switch mode. That matches the official on-device menu.

### Still open (interoperability with the official remote)
- 0.1° is very likely from the published ranges, but **exact direction and zero against an official unit were not checked** (no second unit or official unit was on hand). The mapping through the bridge behaves exactly.
- Interoperability with raw Arduino `esp_now` (no library header) is unchecked (the leftover question in section 2).
- `components/espnow_poc/` (the proof of concept) is finished with this implementation. It stays in the tree with its gate off (it can be deleted later).

## Reference files (m5stack/StackChan)
- `firmware/main/apps/app_espnow_ctrl/app_espnow_ctrl.cpp` (the protocol itself, the 8-byte packet, and the role/channel/id UI)
- `firmware/main/hal/hal_espnow.cpp` (Wi-Fi and ESP-NOW init, send, laser GPIO2)
- `remote/code/main/esp_now/esp_now_init.c` (what the remote sends on the wire, same settings)
- `remote/code/main/StackChan-RemoteControl-ESPNow.cpp` / `joystick/joystick_handle.c` (JoyC to packet)
