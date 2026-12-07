// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>

namespace stackchan::conversation {

// How long an open xAI session may sit with no user speech and no assistant
// audio before it hangs up. A hard cap ends it even if the room stays busy.
inline constexpr std::uint32_t kIdleHangupMs = 30000;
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

inline bool session_idle_hangup(const XaiSession& session, std::uint32_t now_ms, bool quiet) noexcept {
    if (!session.open || !quiet || session.last_activity_ms == 0) {
        return false;
    }
    return now_ms - session.last_activity_ms >= kIdleHangupMs;
}

inline bool session_hard_cap(const XaiSession& session, std::uint32_t now_ms) noexcept {
    if (!session.open || session.started_ms == 0) {
        return false;
    }
    return now_ms - session.started_ms >= kSessionCapMs;
}

} // namespace stackchan::conversation
