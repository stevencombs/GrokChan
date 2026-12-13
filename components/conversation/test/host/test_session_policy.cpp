// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include <cstdint>
#include <cstdio>

#include "conversation/session_policy.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

void report(bool ok, const char* expr, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d  CHECK(%s)\n", line, expr);
    }
}

#define CHECK(cond) report((cond), #cond, __LINE__)

using stackchan::conversation::SessionCause;
using stackchan::conversation::XaiSession;
using stackchan::conversation::kIdleHangupMs;
using stackchan::conversation::kSessionCapMs;
using stackchan::conversation::may_open_xai_session;
using stackchan::conversation::may_stream_mic_to_xai;
using stackchan::conversation::open_xai_session;
using stackchan::conversation::session_after_boot;
using stackchan::conversation::XaiFailureAction;
using stackchan::conversation::hangup_when_say_playback_done;
using stackchan::conversation::provider_may_retry_connect;
using stackchan::conversation::cause_after_screen_tap;
using stackchan::conversation::session_hard_cap;
using stackchan::conversation::tap_ends_open_session;
using stackchan::conversation::session_idle_hangup;
using stackchan::conversation::wake_word_enabled;
using stackchan::conversation::xai_failure_action;

void test_boot_is_closed() {
    const XaiSession boot = session_after_boot();
    CHECK(!boot.open);
    CHECK(boot.cause == SessionCause::None);
    CHECK(!may_stream_mic_to_xai(boot));
    CHECK(!may_open_xai_session(SessionCause::None));
    CHECK(!session_idle_hangup(boot, kIdleHangupMs + 1, true));
    CHECK(!session_hard_cap(boot, kSessionCapMs + 1));
}

void test_only_tap_or_say_opens() {
    CHECK(may_open_xai_session(SessionCause::Tap));
    CHECK(may_open_xai_session(SessionCause::McpSay));
    const XaiSession refused = open_xai_session(SessionCause::None, 1000);
    CHECK(!refused.open);
    CHECK(!may_stream_mic_to_xai(refused));

    const XaiSession tap = open_xai_session(SessionCause::Tap, 1000);
    CHECK(tap.open);
    CHECK(may_stream_mic_to_xai(tap));
    const XaiSession say = open_xai_session(SessionCause::McpSay, 1000);
    CHECK(say.open);
    CHECK(may_stream_mic_to_xai(say));

    XaiSession open_but_unowned = tap;
    open_but_unowned.cause = SessionCause::None;
    CHECK(!may_stream_mic_to_xai(open_but_unowned));
}

void test_xai_does_not_reconnect() {
    CHECK(xai_failure_action() == XaiFailureAction::EndSession);
    CHECK(xai_failure_action() != XaiFailureAction::ReconnectLoop);
    CHECK(!provider_may_retry_connect(true));
    CHECK(provider_may_retry_connect(false));
}

void test_mcp_say_hangs_up_when_playback_finishes() {
    CHECK(!hangup_when_say_playback_done(SessionCause::McpSay, false, true));
    CHECK(!hangup_when_say_playback_done(SessionCause::McpSay, true, false));
    CHECK(hangup_when_say_playback_done(SessionCause::McpSay, true, true));
    CHECK(!hangup_when_say_playback_done(SessionCause::Tap, true, true));
    CHECK(!hangup_when_say_playback_done(SessionCause::None, true, true));

    XaiSession tap = open_xai_session(SessionCause::Tap, 1000);
    CHECK(!session_idle_hangup(tap, 1000 + 1000, true));
    CHECK(session_idle_hangup(tap, 1000 + kIdleHangupMs, true));
}

void test_no_wake_word() {
    CHECK(!wake_word_enabled());
    CHECK(!may_open_xai_session(SessionCause::None));
}

void test_quiet_clock_waits_for_ready() {
    XaiSession connecting = open_xai_session(SessionCause::Tap, 1000);
    connecting.last_activity_ms = 0;
    CHECK(connecting.open);
    CHECK(!session_idle_hangup(connecting, 1000 + kIdleHangupMs + 20000, true));
    connecting.last_activity_ms = 8000;
    CHECK(!session_idle_hangup(connecting, 8000 + kIdleHangupMs - 1, true));
    CHECK(session_idle_hangup(connecting, 8000 + kIdleHangupMs, true));
}

void test_tap_converts_mcp_say() {
    CHECK(!tap_ends_open_session(SessionCause::McpSay));
    CHECK(tap_ends_open_session(SessionCause::Tap));
    CHECK(!tap_ends_open_session(SessionCause::None));
    CHECK(cause_after_screen_tap(SessionCause::McpSay) == SessionCause::Tap);
    CHECK(cause_after_screen_tap(SessionCause::Tap) == SessionCause::Tap);
}

void test_hangup() {
    CHECK(kIdleHangupMs == 10000);
    constexpr std::uint32_t kStart = 1000;
    XaiSession session = open_xai_session(SessionCause::Tap, kStart);
    // last_activity_ms is the end of playback or the last user speech.
    CHECK(!session_idle_hangup(session, kStart + kIdleHangupMs - 1, true));
    CHECK(session_idle_hangup(session, kStart + kIdleHangupMs, true));
    // quiet=false: a reply is still playing, or the user is still talking.
    CHECK(!session_idle_hangup(session, kStart + kIdleHangupMs, false));
    CHECK(!session_idle_hangup(session, kStart + kIdleHangupMs + 5000, false));
    CHECK(!session_hard_cap(session, kStart + kSessionCapMs - 1));
    CHECK(session_hard_cap(session, kStart + kSessionCapMs));
}

} // namespace

int main() {
    test_boot_is_closed();
    test_only_tap_or_say_opens();
    test_xai_does_not_reconnect();
    test_mcp_say_hangs_up_when_playback_finishes();
    test_no_wake_word();
    test_quiet_clock_waits_for_ready();
    test_tap_converts_mcp_say();
    test_hangup();
    if (g_failures != 0) {
        std::fprintf(stderr, "session_policy: %d/%d checks FAILED\n", g_failures, g_checks);
        return 1;
    }
    std::printf("session_policy: %d checks passed\n", g_checks);
    return 0;
}
