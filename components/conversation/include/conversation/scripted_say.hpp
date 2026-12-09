// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace stackchan::conversation {

// How the live xAI session looks to POST /mcp/say.
// Down: no session (booting, yielded, or not the xAI provider).
// Ready: listening, and the user is not mid-utterance.
// Busy: thinking, speaking, or the user is currently talking.
enum class SayPhase : std::uint8_t {
    Down,
    Ready,
    Busy,
};

// What the HTTP handler should do with one say request.
enum class SayAccept : std::uint8_t {
    PlayNow,      // inject into the live xAI session now
    Queued,       // one slot, spoken when the current turn drains
    Busy,         // the one slot is already taken → HTTP 409
    Unavailable,  // xAI is not the provider and the text is not kana → HTTP 503
    Jtts,         // kana, and xAI is down → on-device Japanese engine
};

struct SayJob {
    std::string text;
    std::string speaker;
    bool kana{false};
};

struct ParsedSay {
    std::string text;
    std::string expression;
    std::string speaker;
    // Static string when the body cannot be spoken. Null on success.
    const char* error{nullptr};
};

// Plain UTF-8 body, or a JSON object {"text","expression"?,"speaker"?}.
// A body whose first non-space character is '{' is JSON; a broken object is
// an error (it is not spoken as text). Query values fill expression and
// speaker only when the JSON object omits them.
ParsedSay parse_say_body(std::string_view body, std::string_view query_expression,
                         std::string_view query_speaker);

// True when the text is hiragana/katakana (plus light punctuation) and
// contains at least one kana letter. Latin, digits, and kanji are not kana.
bool is_kana_utterance(std::string_view text);

// Pure queue policy. `slot_taken` means one scripted line is already waiting.
SayAccept decide_say(SayPhase phase, bool slot_taken, bool kana);

// HTTP answer for one decision. An accepted English line is 202 with
// queued=true and does not wait for the websocket or for playback.
// Busy stays 409. Unavailable stays 503. Kana on the local engine is 200.
struct SayHttpContract {
    int status{400};
    bool queued{false};
    bool waits_for_playback{false};
};

inline SayHttpContract say_http_contract(SayAccept accept) noexcept {
    switch (accept) {
    case SayAccept::PlayNow:
    case SayAccept::Queued:
        return SayHttpContract{202, true, false};
    case SayAccept::Busy:
        return SayHttpContract{409, false, false};
    case SayAccept::Unavailable:
        return SayHttpContract{503, false, false};
    case SayAccept::Jtts:
        return SayHttpContract{200, false, false};
    }
    return SayHttpContract{400, false, false};
}

// response.create JSON that asks the current session voice to speak `text`
// exactly. The object has no voice field, so the live session voice is unchanged.
std::string verbatim_response_json(std::string_view text);

// Log label: letters, digits, space, and ._- only, at most 32 characters.
// Empty or fully stripped labels become "-".
std::string say_log_label(std::string_view speaker);

// Outcome of a line the HTTP handler is waiting on.
enum class SayResult : std::uint8_t {
    None,
    Pending,
    Spoken,
    Refused, // xAI upgrade returned 401, 402, or 403
    Failed,
};

// One-deep mailbox shared by the HTTP sink and the conversation task.
void scripted_say_set_phase(SayPhase phase);
SayPhase scripted_say_phase();
SayAccept scripted_say_submit(SayJob job);
SayResult scripted_say_result();
void scripted_say_set_result(SayResult result);
// Pops the waiting job only while the phase is Ready.
bool scripted_say_take(SayJob& out);
bool scripted_say_pending();
// Drops a waiting job when the phase is Down (provider has no xAI session).
std::optional<SayJob> scripted_say_abandon();
void scripted_say_reset();

} // namespace stackchan::conversation
