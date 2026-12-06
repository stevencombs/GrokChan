// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace stackchan::conversation {

// Transcription often lands after the audio. Dropping the turn at 4 s was
// cancelling a real "retro bot" whose text had not arrived yet.
inline constexpr std::uint32_t kWakeHoldMs = 7000;
// The server often splits the wake phrase into back-to-back transcripts
// ("retro" then "bot"). The first half stays eligible for this long.
inline constexpr std::uint32_t kWakeFragmentMs = 3000;

// "retro bot", "retro-bot", "retrobot", and "hey retro bot".
// "hey retro" and "robot" do not wake.
inline bool wake_phrase(std::string_view text) {
    std::string lower;
    std::string compact;
    lower.reserve(text.size());
    compact.reserve(text.size());
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<unsigned char>(c - 'A' + 'a');
        lower.push_back(static_cast<char>(c));
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            compact.push_back(static_cast<char>(c));
    }
    if (compact.find("retrobot") != std::string::npos)
        return true;

    const auto word_at = [](std::string_view hay, std::string_view word, std::size_t pos) {
        const bool left =
            pos == 0 || !((hay[pos - 1] >= 'a' && hay[pos - 1] <= 'z') || (hay[pos - 1] >= '0' && hay[pos - 1] <= '9'));
        const std::size_t end = pos + word.size();
        const bool right =
            end >= hay.size() || !((hay[end] >= 'a' && hay[end] <= 'z') || (hay[end] >= '0' && hay[end] <= '9'));
        return left && right;
    };
    const auto contains_word = [&](std::string_view word) {
        for (std::size_t pos = 0; (pos = lower.find(word, pos)) != std::string::npos; ++pos) {
            if (word_at(lower, word, pos))
                return true;
        }
        return false;
    };
    if (!contains_word("retro"))
        return false;
    return contains_word("bot");
}

// The transcript is a wake and nothing else ("retro bot", "hey retro bot").
// "retro bot, what time is it" is a real request and is not wake-only.
inline bool wake_phrase_only(std::string_view text) {
    if (!wake_phrase(text))
        return false;
    std::string compact;
    compact.reserve(text.size());
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<unsigned char>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            compact.push_back(static_cast<char>(c));
    }
    if (compact == "retrobot" || compact == "heyretrobot")
        return true;

    std::string token;
    bool extra = false;
    auto flush = [&]() {
        if (token.empty())
            return;
        if (token != "hey" && token != "retro" && token != "bot" && token != "retrobot")
            extra = true;
        token.clear();
    };
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<unsigned char>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            token.push_back(static_cast<char>(c));
        else
            flush();
    }
    flush();
    return !extra;
}

// First half of a split wake phrase. Not itself a wake, but the next
// transcript can still complete it ("retro" + "bot", "hey retro" + "bot").
inline bool pending_wake_fragment(std::string_view text) {
    if (text.empty() || wake_phrase(text))
        return false;
    std::string lower;
    std::string compact;
    lower.reserve(text.size());
    compact.reserve(text.size());
    for (unsigned char c : text) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<unsigned char>(c - 'A' + 'a');
        lower.push_back(static_cast<char>(c));
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            compact.push_back(static_cast<char>(c));
    }
    constexpr std::string_view kCompact = "retrobot";
    if (compact.size() >= 5 && compact.size() < kCompact.size() && kCompact.substr(0, compact.size()) == compact) {
        return true;
    }
    const auto word_at = [](std::string_view hay, std::string_view word, std::size_t pos) {
        const bool left =
            pos == 0 || !((hay[pos - 1] >= 'a' && hay[pos - 1] <= 'z') || (hay[pos - 1] >= '0' && hay[pos - 1] <= '9'));
        const std::size_t end = pos + word.size();
        const bool right =
            end >= hay.size() || !((hay[end] >= 'a' && hay[end] <= 'z') || (hay[end] >= '0' && hay[end] <= '9'));
        return left && right;
    };
    bool retro = false;
    bool bot = false;
    for (std::size_t pos = 0; (pos = lower.find("retro", pos)) != std::string::npos; ++pos) {
        if (word_at(lower, "retro", pos))
            retro = true;
    }
    for (std::size_t pos = 0; (pos = lower.find("bot", pos)) != std::string::npos; ++pos) {
        if (word_at(lower, "bot", pos))
            bot = true;
    }
    return retro && !bot;
}

// `fragment_age_ms` is the age of the previous transcript. Pass a value
// greater than `fragment_window_ms` when there is no saved fragment.
inline bool accept_wake_transcript(std::string_view fragment, std::uint32_t fragment_age_ms,
                                   std::uint32_t fragment_window_ms, std::string_view text) {
    if (wake_phrase(text))
        return true;
    if (fragment.empty() || fragment_age_ms > fragment_window_ms)
        return false;
    std::string joined;
    joined.reserve(fragment.size() + 1 + text.size());
    joined.append(fragment.data(), fragment.size());
    joined.push_back(' ');
    joined.append(text.data(), text.size());
    return wake_phrase(joined);
}

// True while a partial wake fragment is still inside both the fragment
// window and the hold window. The turn must not be rejected in that interval.
inline bool wake_fragment_hold_open(bool fragment_is_pending, std::uint32_t fragment_age_ms,
                                    std::uint32_t fragment_window_ms, std::uint32_t hold_age_ms,
                                    std::uint32_t hold_window_ms) {
    return fragment_is_pending && fragment_age_ms <= fragment_window_ms && hold_age_ms <= hold_window_ms;
}

} // namespace stackchan::conversation
