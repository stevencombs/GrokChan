// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include <cstdio>
#include <string>
#include <string_view>

#include <cJSON.h>

#include "conversation/scripted_say.hpp"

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

using stackchan::conversation::decide_say;
using stackchan::conversation::is_kana_utterance;
using stackchan::conversation::parse_say_body;
using stackchan::conversation::SayAccept;
using stackchan::conversation::SayJob;
using stackchan::conversation::SayPhase;
using stackchan::conversation::say_log_label;
using stackchan::conversation::scripted_say_abandon;
using stackchan::conversation::scripted_say_pending;
using stackchan::conversation::scripted_say_reset;
using stackchan::conversation::scripted_say_set_phase;
using stackchan::conversation::say_http_contract;
using stackchan::conversation::scripted_say_submit;
using stackchan::conversation::scripted_say_take;
using stackchan::conversation::verbatim_response_json;

void test_kana() {
    CHECK(is_kana_utterance("こんにちは"));
    CHECK(is_kana_utterance("コンニチハ"));
    CHECK(is_kana_utterance("  こんにちは。 "));
    CHECK(is_kana_utterance("やった！"));
    CHECK(!is_kana_utterance("Hello from Discord"));
    CHECK(!is_kana_utterance("hello こんにちは"));
    CHECK(!is_kana_utterance("漢字"));
    CHECK(!is_kana_utterance("123"));
    CHECK(!is_kana_utterance("..."));
    CHECK(!is_kana_utterance(""));
    CHECK(!is_kana_utterance("   "));
}

void test_decide() {
    CHECK(decide_say(SayPhase::Ready, false, false) == SayAccept::PlayNow);
    CHECK(decide_say(SayPhase::Ready, false, true) == SayAccept::PlayNow);
    CHECK(decide_say(SayPhase::Busy, false, false) == SayAccept::Queued);
    CHECK(decide_say(SayPhase::Busy, false, true) == SayAccept::Queued);
    CHECK(decide_say(SayPhase::Busy, true, false) == SayAccept::Busy);
    CHECK(decide_say(SayPhase::Ready, true, true) == SayAccept::Busy);
    CHECK(decide_say(SayPhase::Down, false, false) == SayAccept::Queued);
    CHECK(decide_say(SayPhase::Down, false, true) == SayAccept::Jtts);
    CHECK(decide_say(SayPhase::Down, true, true) == SayAccept::Busy);
}

void test_verbatim_json() {
    const std::string json = verbatim_response_json("Hello from Discord");
    cJSON* root = cJSON_Parse(json.c_str());
    CHECK(root != nullptr);
    const cJSON* type = cJSON_GetObjectItemCaseSensitive(root, "type");
    CHECK(cJSON_IsString(type));
    CHECK(std::string_view{type->valuestring} == "response.create");
    CHECK(cJSON_GetObjectItemCaseSensitive(root, "voice") == nullptr);
    const cJSON* response = cJSON_GetObjectItemCaseSensitive(root, "response");
    CHECK(cJSON_IsObject(response));
    CHECK(cJSON_GetObjectItemCaseSensitive(response, "voice") == nullptr);
    const cJSON* instructions = cJSON_GetObjectItemCaseSensitive(response, "instructions");
    CHECK(cJSON_IsString(instructions));
    const std::string_view text{instructions->valuestring};
    CHECK(text.find("verbatim") != std::string_view::npos);
    CHECK(text.find("Hello from Discord") != std::string_view::npos);
    cJSON_Delete(root);

    const std::string quoted = verbatim_response_json("say \"hi\"\nnext");
    cJSON* quoted_root = cJSON_Parse(quoted.c_str());
    CHECK(quoted_root != nullptr);
    const cJSON* quoted_instructions =
        cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(quoted_root, "response"), "instructions");
    CHECK(cJSON_IsString(quoted_instructions));
    CHECK(std::string_view{quoted_instructions->valuestring}.find("say \"hi\"\nnext") != std::string_view::npos);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(quoted_root, "response"), "voice") ==
          nullptr);
    cJSON_Delete(quoted_root);
}

void test_parse() {
    const auto plain = parse_say_body("  Hello from Discord  ", "happy", "retroBot");
    CHECK(plain.error == nullptr);
    CHECK(plain.text == "Hello from Discord");
    CHECK(plain.expression == "happy");
    CHECK(plain.speaker == "retroBot");

    const auto json = parse_say_body(R"({"text":"Hello","expression":"sad","speaker":"discord"})", "happy", "other");
    CHECK(json.error == nullptr);
    CHECK(json.text == "Hello");
    CHECK(json.expression == "sad");
    CHECK(json.speaker == "discord");

    const auto query_fill = parse_say_body(R"({"text":"Hello"})", "happy", "retroBot");
    CHECK(query_fill.error == nullptr);
    CHECK(query_fill.expression == "happy");
    CHECK(query_fill.speaker == "retroBot");

    const auto broken = parse_say_body("{not json", "", "");
    CHECK(broken.error != nullptr);
    CHECK(std::string_view{broken.error} == "bad json");
    CHECK(broken.text.empty());

    const auto missing = parse_say_body(R"({"expression":"happy"})", "", "");
    CHECK(missing.error != nullptr);
    CHECK(std::string_view{missing.error} == "text is required");

    const auto empty = parse_say_body("   ", "", "");
    CHECK(empty.error != nullptr);
    CHECK(std::string_view{empty.error} == "empty text");

    const auto bad_field = parse_say_body(R"({"text":"Hello","expression":1})", "", "");
    CHECK(bad_field.error != nullptr);
    CHECK(std::string_view{bad_field.error} == "bad json");
}

void test_log_label() {
    CHECK(say_log_label("retroBot") == "retroBot");
    CHECK(say_log_label("retro bot") == "retro bot");
    CHECK(say_log_label("  ") == "-");
    CHECK(say_log_label("bad\nname") == "badname");
    CHECK(say_log_label("abcdefghijklmnopqrstuvwxyz0123456789") == "abcdefghijklmnopqrstuvwxyz012345");
}

void test_http_contract() {
    const auto now = say_http_contract(SayAccept::PlayNow);
    const auto queued = say_http_contract(SayAccept::Queued);
    CHECK(now.status == 202);
    CHECK(queued.status == 202);
    CHECK(now.queued && queued.queued);
    CHECK(!now.waits_for_playback);
    CHECK(!queued.waits_for_playback);
    CHECK(say_http_contract(SayAccept::Busy).status == 409);
    CHECK(say_http_contract(SayAccept::Unavailable).status == 503);
    CHECK(say_http_contract(SayAccept::Jtts).status == 200);
    CHECK(!say_http_contract(SayAccept::Jtts).waits_for_playback);
}

void test_mailbox() {
    scripted_say_reset();
    SayJob english;
    english.text = "Hello";
    english.speaker = "retroBot";
    english.kana = false;

    CHECK(scripted_say_submit(english) == SayAccept::Queued);
    CHECK(scripted_say_pending());
    scripted_say_reset();
    CHECK(!scripted_say_pending());

    SayJob kana;
    kana.text = "こんにちは";
    kana.kana = true;
    CHECK(scripted_say_submit(kana) == SayAccept::Jtts);
    CHECK(!scripted_say_pending());

    scripted_say_set_phase(SayPhase::Busy);
    CHECK(scripted_say_submit(english) == SayAccept::Queued);
    CHECK(scripted_say_pending());
    CHECK(scripted_say_submit(english) == SayAccept::Busy);

    SayJob taken;
    CHECK(!scripted_say_take(taken));
    scripted_say_set_phase(SayPhase::Ready);
    CHECK(scripted_say_take(taken));
    CHECK(taken.text == "Hello");
    CHECK(taken.speaker == "retroBot");
    CHECK(!scripted_say_pending());
    CHECK(!scripted_say_take(taken));

    scripted_say_set_phase(SayPhase::Ready);
    CHECK(scripted_say_submit(english) == SayAccept::PlayNow);
    CHECK(scripted_say_pending());
    scripted_say_set_phase(SayPhase::Down);
    const auto dropped = scripted_say_abandon();
    CHECK(dropped.has_value());
    CHECK(dropped->text == "Hello");
    CHECK(!scripted_say_pending());
    scripted_say_reset();
}

} // namespace

int main() {
    test_kana();
    test_decide();
    test_verbatim_json();
    test_parse();
    test_log_label();
    test_http_contract();
    test_mailbox();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    std::printf("%d checks passed\n", g_checks);
    return 0;
}
