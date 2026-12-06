// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0
#pragma once
// [ASR Phase 0/1] Bring up esp-sr AFE + WakeNet. On wake-word detection,
// drive the expression and balloon through SharedState.
// app_main calls this once, and only when CONFIG_STACKCHAN_ASR_ENABLED.
namespace stackchan::app {
class SharedState;
}
void asr_probe_run(stackchan::app::SharedState& state);
