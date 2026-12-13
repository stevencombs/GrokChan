// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <string>

namespace stackchan::wifi_config {

// DNS + plain TCP probes for api.x.ai:443 and 1.1.1.1:443. Logs on tag
// "netdiag". At most one run every 30 s. Safe to call from the Wi-Fi event
// task: request() returns immediately and probes on its own task.
void netdiag_request();

// Same probe, on the caller's task. Returns at once when the last run is
// still inside the 30 s window. Needs a deep stack (getaddrinfo + two TCP
// probes). The conversation task is too small for this; use netdiag_ensure.
void netdiag_run();

// Make sure a probe has finished before an xAI connect. Runs the work on
// the netdiag task, then waits for it. No-op when the last result is
// younger than 30 s.
void netdiag_ensure();

// Last probe as a JSON object. "{}" until the first run finishes.
// No hostnames beyond api.x.ai, no keys, no URLs from config.
std::string netdiag_json();

} // namespace stackchan::wifi_config
