# audio-cli

A **browser-free** CLI for the same BLE audio stream as the "play an audio file (BLE streaming)" control in `tools/settings.html`. The wire protocol (X25519 + AES-256-GCM, AudioControl/AudioData characteristics, ADTS AAC streaming) is reimplemented in Rust.

## Why it exists

Sending audio from `tools/settings.html` drops the BLE link after about 40 seconds (`reason=531`; Chrome reports `HCI 0x13 Remote User Terminated Connection`). This tool separates a Chrome / OS BLE-stack cause from a device-side cause.

Send the same file with the CLI:

- **If it finishes**, the Chrome write-queue behaviour is the cause. The settings tool needs tighter pacing or a similar change.
- **If it still drops at about 40 seconds**, the cause is the device BLE stack (NimBLE) or the link layer on both ends. NimBLE needs tuning.

## Build

```sh
cd tools/audio-cli
cargo build --release
```

On Linux you need Bluetooth headers and DBus (`libbluetooth-dev libdbus-1-dev`).
macOS uses CoreBluetooth and Windows uses WinRT, both through btleplug.

## Input format

The file must be AAC in ADTS frames. Convert any source with ffmpeg:

```sh
ffmpeg -i input.mp3 -c:a aac -b:a 96k -ar 48000 -ac 1 -f adts out.aac
```

Without `-f adts` the output is an MP4 container, there is no ADTS sync word, and playback fails.

## Usage

```sh
./target/release/audio-cli --device Stackchan-E2604E --file out.aac

# more specific
./target/release/audio-cli \
    --device Stackchan- \
    --file out.aac \
    --chunk-size 250 \
    --rate-kbps 6 \
    --flush-every 16
```

## Options

| Flag | Default | Meaning |
|---|---|---|
| `--device <prefix>` | `Stackchan-` | BLE local-name prefix. Connects to the first match |
| `--file <path>` | (required) | ADTS AAC file |
| `--chunk-size <N>` | 250 | Plaintext bytes per BLE write. Encryption adds 28 bytes; the cap is 512 |
| `--rate-kbps <K>` | 6.0 | Target throughput, a little under real BLE throughput |
| `--flush-every <N>` | 16 | One write-with-response every N writes. `1` means every write waits for a response (slower, steadier) |
| `--sample-rate <Hz>` | 48000 | `sample_rate` written in `begin` (in practice detected from the ADTS header) |
| `--handshake-only` | false | Connect, exchange keys, and exit (link check) |

## Troubleshooting

- Linux: if it will not run, grant capabilities with `sudo setcap 'cap_net_raw,cap_net_admin+eip' target/release/audio-cli`
- If scanning takes more than 20 seconds, the device is not advertising, or it is already connected to another central
