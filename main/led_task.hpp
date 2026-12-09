// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include "board/led_strip.hpp"
#include "shared_state.hpp"

namespace stackchan::app {

struct LedTaskArgs {
    SharedState* state;
    board::LedStrip* strip; // owned by Board, never null when start_led_task is called
};

// Core 1, priority 2, 20 Hz. The strip follows the speech envelope.
void start_led_task(LedTaskArgs& args);

// Iterations of the LED loop. The heartbeat prints this so a frozen
// led_refresh_exit stage is not mistaken for a dead task.
std::uint32_t led_task_loops() noexcept;

} // namespace stackchan::app
