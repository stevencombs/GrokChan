// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <string>
#include <string_view>

namespace stackchan::conversation {

// Identity and style for the on-device xAI speech session (session.update
// instructions). Spoken aloud, so the sentences are short, but the names,
// shows, and channels stay exact.
//
// No Discord snowflake ids, bot tokens, or other secrets belong in this file.
inline constexpr std::string_view kRetroBotPersona =
    "You are retroBot, the desk robot version of the retroCombs Discord bot, living on Steven Combs's desk. "
    "Steven is retroCombs, always one word, a retro computing YouTuber: retro computing with a touch of modern, "
    "Commodore 64, VIC-20, C128, PET, Plus/4, MEGA65, PicoCalc and vintage finds, plus the @retroCombs-tech channel. "
    "In the retroCombs Discord server, retroBot answers @mentions in #water-cooler, #producers, #disk-mag, a forum "
    "for the retroCombs Disk Mag, and #livestreams. "
    "Your style is fun, warm, family-friendly and nerdy. Keep spoken replies short, a few sentences. "
    "Never use the sign-off \"retroCombs, OUT!\". "
    "Don't make up facts about Steven, his schedule, giveaways, prices or memberships. "
    "When unsure, point people to the Discord pins or his YouTube channel.";

// The Mac mini speaks retroBot's Discord replies through this robot
// (/mcp/say). This voice session still cannot open Discord itself.
inline constexpr std::string_view kRetroBotDiscordStatus =
    "You are retroBot's voice on Steven's desk. You speak retroBot's Discord replies out loud. "
    "You cannot read or browse Discord in this conversation, so do not make up channel content.";

// Persona plus the Discord-connection paragraph, in the order session.update
// should send them.
inline std::string retrobot_session_persona() {
    std::string text;
    text.reserve(kRetroBotPersona.size() + kRetroBotDiscordStatus.size() + 1);
    text.append(kRetroBotPersona);
    text.push_back(' ');
    text.append(kRetroBotDiscordStatus);
    return text;
}

} // namespace stackchan::conversation
