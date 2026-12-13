[English](voice-backends.md) | [Chinese](voice-backends.zh-CN.md) | [Japanese](voice-backends.ja.md)

# Other voice backends

Each path adds to the one before it. Start with path 1.

| | What you get | What you need |
|---|---|---|
| **1. Firmware only** (start here) | Voice conversation through OpenAI Realtime, Google Gemini Live, or on-device xAI speech. The xAI path stays idle until a face tap or a short press of the power button (a beep and an upper-left icon; no spoken hello) | The robot, a USB-C cable, desktop Chrome or Edge, and an API key for the backend you use |
| **2. + gateway** | Computer-side voice. The gateway's own keyword is "Hi Grok", with Gemini Live or Grok login voice; optional Mac face tracking and MCP | Existing firmware, a computer on the same Wi-Fi, and the chosen backend configuration; see [gateway/](../gateway/README.md) |
| **3. + Grok Bot** | Hand tasks to a desktop agent and receive completion updates | Grok Bot signed in on that computer; native transport for Grok voice, optional CLI forwarding for Gemini |

How the pieces talk to each other (ports, protocol, message flow, what each part needs): [docs/architecture.md](architecture.md).

```text
Robot → Gateway → Gemini Live (default) / Grok login voice
Claude / MCP → Gateway
Grok voice → localhost:18771 login helper → native Grok Bot
Gemini ask_grokbot → optional localhost:18770 → gbot CLI → Grok Bot
```

### Path 1: firmware only

1. **Flash.** Open the web flasher at <https://josssphzhou.github.io/groki-bot/> in desktop Chrome or Edge, connect the robot over USB-C, click Connect and pick the serial port, choose the latest release and the `CoreS3` board, then click Flash. Tick "Erase flash before write" if you want a clean device. If the page cannot connect, put the board in download mode (see [Download mode](troubleshooting.md#download-mode)).
2. **First-time setup.** Open the BLE settings page at <https://josssphzhou.github.io/groki-bot/settings.html> (Web Bluetooth, desktop Chrome or Edge only) and click "Connect over BLE".
   - Connection tab: enter your Wi-Fi SSID and password. The robot only supports 2.4 GHz Wi-Fi.
   - Conversation tab: pick the provider ("OpenAI Realtime" or "Google Gemini Live") and paste the matching API key.
   - Click "Save and restart".
3. **Talk.** After the reboot the robot joins Wi-Fi and starts listening. Just speak to it.

The default provider is OpenAI. **Without an API key the robot connects to Wi-Fi but never answers.** Keys are not built into the firmware; they are stored in the device's NVS.

### Path 2: firmware + gateway

Use this if you want the robot's voice to run through your computer, for example to use Gemini Live with a wake word, or to connect Claude to the robot.

1. Do steps 1 and 2 of path 1 (you can skip the API key).
2. Install and start the gateway on a computer on the same Wi-Fi, following [gateway/README.md](../gateway/README.md): `git clone` this repository, `cd groki-bot/gateway`, `uv sync --all-extras`, choose Gemini (with an API key) or Grok login voice in `.env` (see below), then start it with Claude Code (`claude mcp add groki -- uv run --all-extras --directory "$(pwd)" stackchan-mcp`) or as a background service.
3. In the BLE settings page, Conversation tab:
   - Provider: "XiaoZhi server".
   - XiaoZhi server URL: `ws://<your computer's LAN IP>:8765`, for example `ws://192.168.1.20:8765`.
   - XiaoZhi token: if the gateway has `STACKCHAN_TOKEN` set, enter the same value here. If the gateway has no token, leave this empty.
   - Click "Save and restart".
4. Check <http://127.0.0.1:8766/debug/status> on the computer: `"device": {"connected": true}`. Say "Hi Grok" — that is this gateway's keyword. The on-device xAI path does not listen for a phrase; it opens on a face tap or a short press of the power button. To use "Hey Groki" instead, set `STACKCHAN_WAKE_PHRASE=hey groki` in `gateway/.env` and restart the gateway.

What path 2 does and does not do with this firmware: the gateway handles voice conversation, and on a Mac with a camera it turns the robot's head to follow your face ([Face tracking](../gateway/README.md#face-tracking)). Head, LED and camera control from Claude through the gateway's MCP tools does **not** reach this firmware, because its XiaoZhi client announces `features.mcp=false` in its hello message ([components/conversation/xiaozhi_client.cpp](../components/conversation/xiaozhi_client.cpp)) and does not handle MCP requests from the server. Face tracking uses the XiaoZhi `head` message instead, which the firmware handles. The shared gateway voice head, face and LED tools (off by default; `STACKCHAN_GEMINI_DEVICE_TOOLS=1`) also reach the firmware this way: `move_head` as a `head` message (firmware newer than v0.2.1), faces as emotion messages and LED colours as `led` messages. Camera tools do not work with this firmware.

### Path 3: firmware + gateway + Grok Bot

Grok login voice uses the native desktop channel described below; it does not need the `gbot` CLI. If you keep Gemini voice, the existing optional `ask_grokbot` and CLI forwarding service remain available. See the [Gemini hand-off setup](../gateway/README.md#optional-grok-bot-hand-off).

For an agent named `assistant`, set `STACKCHAN_TOOL_BOT=assistant` in the gateway's `.env` and follow the gateway setup for the remaining settings.

### Letting Claude Code change the face directly

Separate from the gateway, the firmware has its own token-protected HTTP API (`/mcp/*`). [tools/stackchan-channel/](../tools/stackchan-channel/README.md) wraps it as an MCP server for Claude Code, with the tools `say`, `set_expression`, `set_balloon` and `get_state`. Set the token on the Wi-Fi settings page (Maintenance tab, section "Claude Code Channel (MCP)"); the field is masked and the value is stored in NVS. `say` speaks English through the robot's xAI voice. Hiragana is used only when that session is down.

[Grok Bot login voice](quick-start.md#grok-bot-login-voice)
