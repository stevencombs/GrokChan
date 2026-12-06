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

// Pinned to core 1, 10 Hz. Left side stays a power light. Right side shows a
// new colour while the bot is speaking. Brightness still comes from SharedState.
void start_led_task(LedTaskArgs& args);

} // namespace stackchan::app
