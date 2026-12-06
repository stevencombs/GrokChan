// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// Download an HMM voice (.htsvoice) from GitHub Pages and install it on the
// voice partition in flash.
//
// Synchronous on purpose: internal RAM is fragmented at steady state (the
// largest free block is about 10 KiB), so a 16 KiB contiguous internal stack
// for the mbedTLS handshake and the hts parse cannot be allocated at runtime.
// There is no worker task. Download and install run on the httpd task stack
// reserved at boot (16 KiB internal, set in start_http_server). The caller
// (POST /api/hmm-voice/fetch) blocks for that whole time.
//
// The URL is assembled here so a caller cannot point it elsewhere. The caller
// passes only a checked voice id (letters, digits, . _ -, no ".."), and the
// device builds
//   https://sefuzhou770801-hub.github.io/groki-bot/voices/<id>.htsvoice
// itself. The voices.json manifest comes from the same host and is handed to the UI.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace stackchan::wifi_config::voice_fetch {

// Install callback. Receives the raw .htsvoice bytes. nullptr on success,
// otherwise a static error string (same shape as HmmVoiceSink).
using InstallFn = std::function<const char*(const std::uint8_t* data, std::size_t len)>;

// Download voices/<id>.htsvoice and install it with install_fn.
// nullptr on success, otherwise a static error string for the HTTP response.
// Blocks the calling thread (the httpd task) for several to tens of seconds.
const char* fetch_and_install(const std::string& voice_id, const InstallFn& install);

// Fetch the Pages voices.json manifest over HTTPS and write it to out.
// Returns true on success.
bool fetch_manifest(std::string& out);

}  // namespace stackchan::wifi_config::voice_fetch
