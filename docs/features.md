[English](features.md) | [Chinese](features.zh-CN.md) | [Japanese](features.ja.md)

# Features

![Eye-ring compositing pipeline: 18 eye rings blended with four weight sets, squashed vertically, then written to screen coordinates](images/expression-engine.svg)

![AI voice conversation: the microphone connects to one of three services over WebSocket; replies drive audio, mouth shape, expression and servos](images/voice-flow.svg)

- **Expression engine**: aora eye-ring contours (48 points per eye), 15 expressions, blink, ring cycling and four-weight blending. The body layer keeps breathing, happy bounce, squash while speaking, shy floating hearts and blush.
- **AI voice conversation**: WebSocket connection to OpenAI Realtime, Google Gemini Live, xAI Speech-to-Speech, or a XiaoZhi server. On the xAI path the robot stays idle until you tap the face or short-press the power button. A short beep and a red dot at the upper left (same row as the battery mark, matching margins) show that it is awake; it does not say hello. A second tap or short press ends the session. A tap-started session plays a second, rising tone when the session is ready; the 10 second quiet clock starts then, and again when you start talking. It does not close during a reply or while you are still talking. A tap during a Discord line keeps that session open instead of ending it. It also closes after 5 minutes. `POST /mcp/say` checks the token and the body, queues the line, and answers `202` with `{"ok":true,"engine":"xai","queued":true}` before any xAI connection. The robot then chirps, flashes the ear lights, and looks surprised and then happy, using no xAI credits. The session closes when that line finishes playing. If xAI cannot speak, the face shows doubt for a few seconds and the firmware does not retry. Microphone audio goes up only while the session is connected; reply audio drives the mouth. The half-duplex CoreS3 mutes the microphone while speaking; tap the screen or touch the head to interrupt a reply (barge-in). A long press of the power button still powers the board off.
- **Servo head motion**: SCS0009 yaw and pitch with a trapezoidal velocity profile.
- **Face tracking** (with the gateway on a Mac): a Mac camera tracker finds your face and the gateway turns the head to follow it; following pauses while the robot talks or listens. Setup: [gateway README, Face tracking](../gateway/README.md#face-tracking).
- **Head touch**: Si12T three-zone capacitive touch (front, middle, back); stroking switches to the shy face (Affection). Holding the head sensor for 3 seconds starts one short happy dance (head motion, happy face, ear lights), then the robot returns to its previous pose. A hold during speech does not start the dance.
- **Speech balloon**: reply text on a rounded white panel at the bottom of the screen; long text scrolls as a marquee.
- **Three setup paths**: BLE (NimBLE GATT), Wi-Fi STA (mDNS HTTP), SoftAP with a captive portal (iOS friendly).
- **OTA**: dual partitions with boot verification and rollback. Update over BLE in chunks, by local upload over Wi-Fi, or by letting the device fetch the matching board firmware from GitHub Pages.
