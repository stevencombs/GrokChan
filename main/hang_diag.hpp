// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>

#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

namespace stackchan::app {

class SharedState;

// Who last wrote a stage. Kept per writer so a task blocked inside a section
// is not hidden by another task's later marker.
enum class DiagOwner : std::uint8_t {
    Conv = 0,
    Led = 1,
    Ui = 2,
};

// Stable ids stored in RTC_NOINIT. Do not renumber; bump kRtcMagic in
// hang_diag.cpp if a value's meaning changes.
enum class DiagStage : std::uint32_t {
    None = 0,
    Boot = 1,
    ListenSpkEndEnter = 2,
    ListenSpkEndExit = 3,
    ListenMic0Enter = 4,
    ListenMic0Exit = 5,
    ListenMic1Enter = 6,
    ListenMic1Exit = 7,
    MicRecordEnter = 8,
    MicRecordExit = 9,
    LedRefreshEnter = 10,
    LedRefreshExit = 11,
    M5UpdateEnter = 12,
    M5UpdateExit = 13,
};

// RAII marker around a suspect call. Always updates the RTC stage. Logs on
// tag "hb" for every non-hot span, and for a hot span only on the first
// entries or when the call takes longer than 50 ms.
#if CONFIG_GROKCHAN_DIAG

class DiagSpan {
public:
    DiagSpan(DiagOwner owner, DiagStage enter, DiagStage leave, const char* name, bool hot);
    ~DiagSpan();

    DiagSpan(const DiagSpan&) = delete;
    DiagSpan& operator=(const DiagSpan&) = delete;

private:
    DiagOwner owner_;
    DiagStage leave_;
    const char* name_;
    bool hot_;
    std::uint32_t n_;
    std::int64_t t0_us_;
};

// Log the previous boot's reset reason, heartbeat uptime, and stage.
// Call once, at the start of app_main, before other work.
void diag_boot_note();

// Core 0, priority 3, 1 s. Safe to call after M5.begin(); no-op if already started.
void diag_start_heartbeat();

// Publish the shared state the heartbeat reads (voice, session, cached battery).
void diag_attach_state(SharedState* state);

#else

class DiagSpan {
public:
    constexpr DiagSpan(DiagOwner, DiagStage, DiagStage, const char*, bool) {}
};

inline void diag_boot_note() {}
inline void diag_start_heartbeat() {}
inline void diag_attach_state(SharedState*) {}

#endif

} // namespace stackchan::app
