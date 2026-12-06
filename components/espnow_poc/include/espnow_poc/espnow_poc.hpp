// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#pragma once

namespace stackchan::app {

// Start the ESP-NOW proof of concept (loops forever, does not return).
// No-op when CONFIG_STACKCHAN_ESPNOW_POC is off. Wi-Fi is brought up here as
// STA on a fixed channel. This is a dedicated mode and does not use the
// normal boot Wi-Fi.
void espnow_poc_run();

}  // namespace stackchan::app
