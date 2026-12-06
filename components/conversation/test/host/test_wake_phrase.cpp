// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include <cstdio>
#include <string_view>

#include "conversation/wake_phrase.hpp"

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

using stackchan::conversation::accept_wake_transcript;
using stackchan::conversation::kWakeFragmentMs;
using stackchan::conversation::kWakeHoldMs;
using stackchan::conversation::pending_wake_fragment;
using stackchan::conversation::wake_fragment_hold_open;
using stackchan::conversation::wake_phrase;
using stackchan::conversation::wake_phrase_only;

void test_full_phrases() {
    CHECK(wake_phrase("retro bot"));
    CHECK(wake_phrase("retro-bot"));
    CHECK(wake_phrase("retrobot"));
    CHECK(wake_phrase("hey retro bot"));
    CHECK(wake_phrase("HEY RETRO BOT"));
    CHECK(wake_phrase("hey, retro bot!"));
    CHECK(wake_phrase("RetroBot"));
    CHECK(!wake_phrase("retro"));
    CHECK(!wake_phrase("bot"));
    CHECK(!wake_phrase("hey retro"));
    CHECK(!wake_phrase("hello"));
    CHECK(!wake_phrase("robot"));
    CHECK(!wake_phrase("hey robot"));
}

void test_wake_only() {
    CHECK(wake_phrase_only("retro bot"));
    CHECK(wake_phrase_only("hey retro bot"));
    CHECK(wake_phrase_only("hey, retro bot!"));
    CHECK(wake_phrase_only("RetroBot"));
    CHECK(wake_phrase_only("hey retrobot"));
    CHECK(!wake_phrase_only("retro bot what time is it"));
    CHECK(!wake_phrase_only("hey retro bot please"));
    CHECK(!wake_phrase_only("retro"));
    CHECK(!wake_phrase_only("hello"));
    CHECK(!wake_phrase_only(""));
}

void test_pending_fragments() {
    CHECK(pending_wake_fragment("retro"));
    CHECK(pending_wake_fragment("hey retro"));
    CHECK(pending_wake_fragment("retro-"));
    CHECK(pending_wake_fragment("retrob"));
    CHECK(!pending_wake_fragment("retro bot"));
    CHECK(!pending_wake_fragment("hey retro bot"));
    CHECK(!pending_wake_fragment("bot"));
    CHECK(!pending_wake_fragment("hello"));
    CHECK(!pending_wake_fragment(""));
}

void test_split_transcripts() {
    CHECK(accept_wake_transcript("retro", 0, kWakeFragmentMs, "bot"));
    CHECK(accept_wake_transcript("hey retro", 500, kWakeFragmentMs, "bot"));
    CHECK(accept_wake_transcript("retro", kWakeFragmentMs, kWakeFragmentMs, "bot"));
    CHECK(!accept_wake_transcript("retro", kWakeFragmentMs + 1, kWakeFragmentMs, "bot"));
    CHECK(accept_wake_transcript("", kWakeFragmentMs + 1, kWakeFragmentMs, "retro bot"));
    CHECK(accept_wake_transcript("", kWakeFragmentMs + 1, kWakeFragmentMs, "retro-bot"));
    CHECK(accept_wake_transcript("", kWakeFragmentMs + 1, kWakeFragmentMs, "retrobot"));
    CHECK(accept_wake_transcript("", kWakeFragmentMs + 1, kWakeFragmentMs, "hey retro bot"));
    CHECK(!accept_wake_transcript("hello", 0, kWakeFragmentMs, "there"));
    CHECK(!accept_wake_transcript("retro", 0, kWakeFragmentMs, "there"));
}

void test_hold_window() {
    CHECK(wake_fragment_hold_open(true, 0, kWakeFragmentMs, 0, kWakeHoldMs));
    CHECK(wake_fragment_hold_open(true, kWakeFragmentMs, kWakeFragmentMs, kWakeHoldMs, kWakeHoldMs));
    CHECK(!wake_fragment_hold_open(true, kWakeFragmentMs + 1, kWakeFragmentMs, 0, kWakeHoldMs));
    CHECK(!wake_fragment_hold_open(true, 0, kWakeFragmentMs, kWakeHoldMs + 1, kWakeHoldMs));
    CHECK(!wake_fragment_hold_open(false, 0, kWakeFragmentMs, 0, kWakeHoldMs));
}

} // namespace

int main() {
    test_full_phrases();
    test_wake_only();
    test_pending_fragments();
    test_split_transcripts();
    test_hold_window();
    if (g_failures == 0) {
        std::printf("[ OK ] wake_phrase: %d checks passed\n", g_checks);
        return 0;
    }
    std::fprintf(stderr, "wake_phrase: %d/%d checks FAILED\n", g_failures, g_checks);
    return 1;
}
