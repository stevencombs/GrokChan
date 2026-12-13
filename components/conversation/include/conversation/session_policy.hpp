// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>

namespace stackchan::conversation {

// Quiet hang-up for a tap-started xAI session. The clock starts at the last
// activity: the end of the robot's playback, or the last detected user
// speech. It does not run while a reply is in progress or the user is
// still talking; the caller passes quiet=false for those. A hard cap ends
// the session even if the room stays busy.
inline constexpr std::uint32_t kIdleHangupMs = 10000;
inline constexpr std::uint32_t kSessionCapMs = 5u * 60u * 1000u;

// Nothing else may open a session. A wake phrase is not a cause.
enum class SessionCause : std::uint8_t {
    None = 0,
    Tap,
    McpSay,
};

struct XaiSession {
    bool open{false};
    SessionCause cause{SessionCause::None};
    std::uint32_t started_ms{0};
    std::uint32_t last_activity_ms{0};
};

// Boot and idle. The socket is closed and the mic must not stream.
inline XaiSession session_after_boot() noexcept {
    return {};
}

inline bool may_open_xai_session(SessionCause cause) noexcept {
    return cause == SessionCause::Tap || cause == SessionCause::McpSay;
}

// Mic audio may reach xAI only while a tap or /mcp/say opened this session.
inline bool may_stream_mic_to_xai(const XaiSession& session) noexcept {
    return session.open && may_open_xai_session(session.cause);
}

inline XaiSession open_xai_session(SessionCause cause, std::uint32_t now_ms) noexcept {
    if (!may_open_xai_session(cause)) {
        return session_after_boot();
    }
    return XaiSession{true, cause, now_ms, now_ms};
}

// quiet is false while the robot is replying or the user is still talking.
// last_activity_ms == 0 means the session is not ready yet: the mic is not
// live, so the 10 s clock must not run.
inline bool session_idle_hangup(const XaiSession& session, std::uint32_t now_ms, bool quiet) noexcept {
    if (!session.open || !quiet || session.last_activity_ms == 0) {
        return false;
    }
    return now_ms - session.last_activity_ms >= kIdleHangupMs;
}

// A tap during /mcp/say keeps the socket and makes the session a tap
// session. A tap during an already-tap session ends it.
inline bool tap_ends_open_session(SessionCause cause) noexcept {
    return cause == SessionCause::Tap;
}

inline SessionCause cause_after_screen_tap(SessionCause cause) noexcept {
    if (cause == SessionCause::McpSay) {
        return SessionCause::Tap;
    }
    return cause;
}

inline bool session_hard_cap(const XaiSession& session, std::uint32_t now_ms) noexcept {
    if (!session.open || session.started_ms == 0) {
        return false;
    }
    return now_ms - session.started_ms >= kSessionCapMs;
}

// A transport error or a dead turn on xAI ends the session. It must not
// enter the reconnect loop.
enum class XaiFailureAction : std::uint8_t { EndSession, ReconnectLoop };

inline XaiFailureAction xai_failure_action() noexcept {
    return XaiFailureAction::EndSession;
}

inline bool provider_may_retry_connect(bool xai) noexcept {
    return !xai;
}

// /mcp/say hangs up once the response is done and the speaker has drained.
// A tap session stays open and uses the idle window.
inline bool hangup_when_say_playback_done(SessionCause cause, bool response_done,
                                          bool playback_drained) noexcept {
    return cause == SessionCause::McpSay && response_done && playback_drained;
}

// No firmware provider has a wake phrase. This stays false so a setting
// cannot turn one back on.
inline bool wake_word_enabled() noexcept {
    return false;
}

} // namespace stackchan::conversation
