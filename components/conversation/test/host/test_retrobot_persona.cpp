// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include <cstdio>
#include <string>
#include <string_view>

#include "conversation/retrobot_persona.hpp"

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

bool has_long_digit_run(std::string_view text) {
    int run = 0;
    for (unsigned char c : text) {
        if (c >= '0' && c <= '9') {
            if (++run >= 8) {
                return true;
            }
        } else {
            run = 0;
        }
    }
    return false;
}

void require_phrase(std::string_view text, std::string_view phrase) {
    if (text.find(phrase) == std::string_view::npos) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] missing phrase: %.*s\n", static_cast<int>(phrase.size()), phrase.data());
    }
    ++g_checks;
}

} // namespace

int main() {
    using stackchan::conversation::kRetroBotDiscordStatus;
    using stackchan::conversation::kRetroBotPersona;
    using stackchan::conversation::retrobot_session_persona;

    const std::string joined = retrobot_session_persona();
    CHECK(joined.find(kRetroBotPersona) != std::string::npos);
    CHECK(joined.find(kRetroBotDiscordStatus) != std::string::npos);
    CHECK(joined.find(kRetroBotPersona) < joined.find(kRetroBotDiscordStatus));

    require_phrase(kRetroBotPersona, "retroBot");
    require_phrase(kRetroBotPersona, "Steven Combs");
    require_phrase(kRetroBotPersona, "retroCombs, always one word");
    require_phrase(kRetroBotPersona, "retro computing with a touch of modern");
    require_phrase(kRetroBotPersona, "Commodore 64");
    require_phrase(kRetroBotPersona, "VIC-20");
    require_phrase(kRetroBotPersona, "C128");
    require_phrase(kRetroBotPersona, "PET");
    require_phrase(kRetroBotPersona, "Plus/4");
    require_phrase(kRetroBotPersona, "MEGA65");
    require_phrase(kRetroBotPersona, "PicoCalc");
    require_phrase(kRetroBotPersona, "@retroCombs-tech");
    require_phrase(kRetroBotPersona, "#water-cooler");
    require_phrase(kRetroBotPersona, "#producers");
    require_phrase(kRetroBotPersona, "#disk-mag");
    require_phrase(kRetroBotPersona, "retroCombs Disk Mag");
    require_phrase(kRetroBotPersona, "#livestreams");
    require_phrase(kRetroBotPersona, "retroCombs, OUT!");
    require_phrase(kRetroBotPersona, "schedule, giveaways, prices or memberships");
    require_phrase(kRetroBotPersona, "Discord pins");
    require_phrase(kRetroBotPersona, "YouTube channel");

    require_phrase(kRetroBotDiscordStatus, "retroBot's voice on Steven's desk");
    require_phrase(kRetroBotDiscordStatus, "speak retroBot's Discord replies out loud");
    require_phrase(kRetroBotDiscordStatus, "cannot read or browse Discord");
    require_phrase(kRetroBotDiscordStatus, "do not make up channel content");
    CHECK(kRetroBotPersona.find("not yet connected") == std::string_view::npos);
    CHECK(kRetroBotDiscordStatus.find("not yet connected") == std::string_view::npos);
    CHECK(kRetroBotDiscordStatus.find("can't read or post") == std::string_view::npos);

    CHECK(!has_long_digit_run(kRetroBotPersona));
    CHECK(!has_long_digit_run(kRetroBotDiscordStatus));
    CHECK(kRetroBotPersona.find("token") == std::string_view::npos);
    CHECK(kRetroBotDiscordStatus.find("token") == std::string_view::npos);

    if (g_failures != 0) {
        std::fprintf(stderr, "%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("%d checks passed\n", g_checks);
    return 0;
}
