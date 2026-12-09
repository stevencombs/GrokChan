English | [Chinese](README.zh-CN.md) | [Japanese](README.ja.md)

![Groki Bot pixel-art banner: a desktop robot shaped like a retro CRT computer, with a round white face on the screen](docs/images/banner.png)
<!-- demo-video
     Demo video to be added. After publishing, place the embed code (iframe or video) below this comment block.
-->

# Groki Bot

Groki Bot is an open-source desktop robot (M5Stack CoreS3 with a Stack-chan base) that you can talk to through the Grok Bot app, with firmware, a computer-side gateway and a Grok Bot link in one repository.

## Features

- Native voice (macOS): talk directly with an agent in the Grok Bot app, using the app's existing login on your Mac, with no separate xAI voice API key.
- Tap the face to talk. The robot answers with a short beep and a red dot on the tan bezel, and does not introduce itself out loud. It hangs up 10 seconds after it finishes speaking or you stop talking, so the xAI session is not left open. A Discord `POST /mcp/say` is answered with HTTP 202 as soon as the line is queued, then a local chirp, before xAI is contacted. Hold the top of the head for 3 seconds for a short happy dance.
- Dynamic face tracking: keep the robot facing you as you move, using your Mac camera for face detection and real-time dual-axis servo steering.
- Framed face on CoreS3: a tan bezel and dark visor, with blinking, a talking mouth, a wider smile during the happy dance, and a sleepy look after about 40 seconds idle. The red awake dot and battery sit on the bezel.
- One-click web flashing and OTA: deploy without setting up a local toolchain, flashing firmware directly from Chrome or Edge and updating over Wi-Fi via on-device OTA.

## Quick Start: Talk via Grok Bot Native Voice

1. Flash the firmware and connect to Wi-Fi: open the web flasher in desktop Chrome or Edge to write the firmware, then configure Wi-Fi on the setup page.
2. Install the gateway on your Mac: clone this repository and sync the dependencies in the `gateway/` directory.
   ```sh
   cd gateway && uv sync --all-extras
   ```
3. Switch to Grok voice: Gemini is the default backend, so set `STACKCHAN_VOICE_BACKEND=gbot` and your agent name and ID in `gateway/.env`, keep the Grok Bot desktop app signed in, run the login helper in a second terminal, start the gateway, and point the robot at the gateway in the BLE settings page.
4. Wake the robot and talk: tap the face or short-press the power button. A short beep and the red dot on the bezel mean it is listening; then ask it something. Hold the top of the head for 3 seconds for a happy dance. The optional desktop gateway still uses its own keyword ("Hi Grok", unless you change it). For environment variables, login bridge commands, and troubleshooting, see [Configure Grok Bot native voice](docs/quick-start.md#configure-grok-bot-native-voice).

For an agent named `assistant`, set `STACKCHAN_TOOL_BOT=assistant` in the gateway's `.env` and follow the gateway setup for the remaining settings.

## Documentation

- [Quick Start and Configuration](docs/quick-start.md)
- [Other Voice Backends](docs/voice-backends.md)
- [Features](docs/features.md)
- [Hardware](docs/hardware.md)
- [Build from Source](docs/build.md)
- [Troubleshooting](docs/troubleshooting.md)
- [Architecture](docs/architecture.md)
- [Repository Structure](docs/repository.md)
- [Gateway](gateway/README.md)

## License

[BSL-1.0](LICENSE) | [Gateway (MIT)](gateway/LICENSE) | [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) | [docs/licenses.html](docs/licenses.html) | [repository](docs/repository.md)

Third-party licenses and attributions are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
