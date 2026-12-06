// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// Shared helper for HTTPS GET through GitHub Pages (custom domain
// www.fugafuga.org). Streaming mode (esp_http_client_open + fetch_headers +
// read) does not follow 30x on its own, so this walks the Location chain,
// upgrades each hop to https, and returns the final status. Used by
// release_ota (firmware OTA) and voice_fetch (HMM voice download).

#pragma once

#include <cstdint>
#include <optional>

#include <esp_http_client.h>

namespace stackchan::wifi_config::https {

// Follow the Pages custom-domain redirect (301 to www.fugafuga.org) by hand.
// On each hop, upgrade an http:// Location to https:// before reconnecting.
// Returns the HTTP status of the final, non-redirect response. open / fetch
// failure, too many hops, or a redirect to a scheme other than http(s) is
// std::nullopt. content_length_out receives the final Content-Length.
std::optional<int> open_follow_redirects(esp_http_client_handle_t client,
                                         std::int64_t& content_length_out);

}  // namespace stackchan::wifi_config::https
