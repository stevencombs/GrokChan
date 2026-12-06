// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
//
// ESP-NOW remote receive, compatible with official M5Stack Stack-chan
// (github.com/m5stack/StackChan). An 8-byte little-endian pose packet
//   [0]=target-id u8, [1..2]=yaw i16, [3..4]=pitch i16, [5..6]=speed i16, [7]=laser u8
// arrives through the espressif/esp-now component (the same transport the
// official firmware uses). The handler runs only when target-id is 0
// (broadcast) or equal to this unit's receiver_id.
//
// This component does not know about main's SharedState or the servos.
// A received pose is handed to the caller (main) through PoseHandler, and
// the caller maps it onto servo target angles. Wi-Fi is initialised as STA
// on a fixed channel with no AP, so it excludes the normal wifi_start (which
// joins an AP). The caller must not call wifi_start in ESP-NOW mode.
// See docs/espnow-m5stackchan-protocol-research.md.

#pragma once

#include <cstdint>
#include <functional>

#include <esp_err.h>
#include <tl/expected.hpp>

namespace stackchan::espnow {

// One pose that passed the filter. Angles are the raw on-wire units (the
// official firmware uses tenths of a degree: yaw ±1280 = ±128.0 degrees,
// pitch 0..900 = 0..90.0 degrees). Mapping them is the caller's job.
struct Pose {
    std::uint8_t target_id = 0;
    std::int16_t yaw = 0;
    std::int16_t pitch = 0;
    std::int16_t speed = 0;
    std::uint8_t laser = 0;
    std::int8_t rssi = 0;  // receive RSSI in dBm (diagnostics)
};

using PoseHandler = std::function<void(const Pose&)>;

struct ReceiverConfig {
    std::uint8_t channel = 1;      // 1..13 (values outside that are clamped to [1,13])
    std::uint8_t receiver_id = 1;  // this unit's id. A pose is kept only when target-id is 0 or this value.
};

// Initialise Wi-Fi (fixed channel) and ESP-NOW, then start receiving. The
// handler runs on ESP-NOW's receive task, so keep it small and thread-safe
// (an atomic store into SharedState is about the limit). A second init of
// esp_netif or the event loop may return ESP_ERR_INVALID_STATE, which is
// accepted. Returns on success; receive continues in the background.
tl::expected<void, esp_err_t> start(const ReceiverConfig& cfg, PoseHandler on_pose);

}  // namespace stackchan::espnow
