// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "conversation/scripted_say.hpp"

#include <cJSON.h>

#include <mutex>

namespace stackchan::conversation {

namespace {

std::string_view trim_view(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\n' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\n' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

bool next_codepoint(std::string_view s, std::size_t& i, char32_t& cp) {
    if (i >= s.size()) {
        return false;
    }
    const auto c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80) {
        cp = c0;
        ++i;
        return true;
    }
    int need = 0;
    char32_t value = 0;
    if ((c0 & 0xE0) == 0xC0) {
        need = 2;
        value = c0 & 0x1F;
    } else if ((c0 & 0xF0) == 0xE0) {
        need = 3;
        value = c0 & 0x0F;
    } else if ((c0 & 0xF8) == 0xF0) {
        need = 4;
        value = c0 & 0x07;
    } else {
        return false;
    }
    if (i + static_cast<std::size_t>(need) > s.size()) {
        return false;
    }
    for (int n = 1; n < need; ++n) {
        const auto cx = static_cast<unsigned char>(s[i + static_cast<std::size_t>(n)]);
        if ((cx & 0xC0) != 0x80) {
            return false;
        }
        value = (value << 6) | (cx & 0x3F);
    }
    i += static_cast<std::size_t>(need);
    cp = value;
    return true;
}

bool kana_letter(char32_t cp) {
    if (cp >= 0x3041 && cp <= 0x3096) {
        return true;
    }
    if (cp == 0x309D || cp == 0x309E) {
        return true;
    }
    if (cp >= 0x30A1 && cp <= 0x30FA) {
        return true;
    }
    if (cp >= 0x30FC && cp <= 0x30FE) {
        return true;
    }
    if (cp >= 0xFF66 && cp <= 0xFF9D) {
        return true;
    }
    return false;
}

bool kana_punctuation(char32_t cp) {
    if (cp == 0x09 || cp == 0x0A || cp == 0x0D || cp == 0x20 || cp == 0x3000) {
        return true;
    }
    if ((cp >= 0x21 && cp <= 0x2F) || (cp >= 0x3A && cp <= 0x40) || (cp >= 0x5B && cp <= 0x60) ||
        (cp >= 0x7B && cp <= 0x7E)) {
        return true;
    }
    if (cp == 0x3001 || cp == 0x3002 || cp == 0x30FB) {
        return true;
    }
    if (cp == 0x300C || cp == 0x300D || cp == 0x300E || cp == 0x300F) {
        return true;
    }
    if (cp == 0xFF01 || cp == 0xFF0C || cp == 0xFF0E || cp == 0xFF1F) {
        return true;
    }
    return false;
}

void json_escape(std::string& out, std::string_view text) {
    for (unsigned char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(kHex[c >> 4]);
                out.push_back(kHex[c & 0x0F]);
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
}

std::string field_or_query(const cJSON* root, const char* key, std::string_view query, const char** error) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (item == nullptr || cJSON_IsNull(item)) {
        return std::string{trim_view(query)};
    }
    if (!cJSON_IsString(item) || item->valuestring == nullptr) {
        *error = "bad json";
        return {};
    }
    if (item->valuestring[0] == '\0') {
        return std::string{trim_view(query)};
    }
    return std::string{item->valuestring};
}

struct Mailbox {
    std::mutex mu;
    SayPhase phase{SayPhase::Down};
    std::optional<SayJob> pending;
    SayResult result{SayResult::None};
};

Mailbox& mailbox() {
    static Mailbox box;
    return box;
}

} // namespace

bool is_kana_utterance(std::string_view text) {
    const std::string_view trimmed = trim_view(text);
    if (trimmed.empty()) {
        return false;
    }
    bool saw_kana = false;
    std::size_t i = 0;
    while (i < trimmed.size()) {
        char32_t cp = 0;
        if (!next_codepoint(trimmed, i, cp)) {
            return false;
        }
        if (kana_letter(cp)) {
            saw_kana = true;
            continue;
        }
        if (!kana_punctuation(cp)) {
            return false;
        }
    }
    return saw_kana;
}

SayAccept decide_say(SayPhase phase, bool slot_taken, bool kana) {
    if (slot_taken) {
        return SayAccept::Busy;
    }
    if (phase == SayPhase::Down) {
        // English is queued so the conversation task can open xAI on demand.
        // Kana still uses the on-device engine when no session is up.
        return kana ? SayAccept::Jtts : SayAccept::Queued;
    }
    if (phase == SayPhase::Busy) {
        return SayAccept::Queued;
    }
    return SayAccept::PlayNow;
}

ParsedSay parse_say_body(std::string_view body, std::string_view query_expression, std::string_view query_speaker) {
    ParsedSay parsed;
    const std::string_view trimmed = trim_view(body);
    if (trimmed.empty()) {
        parsed.error = "empty text";
        return parsed;
    }
    if (trimmed.front() != '{') {
        if (trimmed.size() > 1024) {
            parsed.error = "text too long";
            return parsed;
        }
        parsed.text.assign(trimmed);
        parsed.expression.assign(trim_view(query_expression));
        parsed.speaker.assign(trim_view(query_speaker));
        if (parsed.speaker.size() > 64) {
            parsed.speaker.resize(64);
        }
        return parsed;
    }

    cJSON* root = cJSON_ParseWithLength(trimmed.data(), trimmed.size());
    if (root == nullptr || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        parsed.error = "bad json";
        return parsed;
    }
    const cJSON* text = cJSON_GetObjectItemCaseSensitive(root, "text");
    if (!cJSON_IsString(text) || text->valuestring == nullptr) {
        cJSON_Delete(root);
        parsed.error = "text is required";
        return parsed;
    }
    const std::string_view text_view = trim_view(text->valuestring);
    if (text_view.empty()) {
        cJSON_Delete(root);
        parsed.error = "empty text";
        return parsed;
    }
    if (text_view.size() > 1024) {
        cJSON_Delete(root);
        parsed.error = "text too long";
        return parsed;
    }
    parsed.text.assign(text_view);
    const char* field_error = nullptr;
    parsed.expression = field_or_query(root, "expression", query_expression, &field_error);
    parsed.speaker = field_or_query(root, "speaker", query_speaker, &field_error);
    cJSON_Delete(root);
    if (field_error != nullptr) {
        parsed.error = field_error;
        parsed.text.clear();
        return parsed;
    }
    if (parsed.speaker.size() > 64) {
        parsed.speaker.resize(64);
    }
    return parsed;
}

std::string verbatim_response_json(std::string_view text) {
    // The session voice is already set. This response must not name another one.
    constexpr std::string_view kPrefix =
        "Speak the following text aloud, exactly and verbatim. "
        "Do not add, remove, translate, or paraphrase any word. "
        "Do not call any tool. Do not greet, explain, or add anything after the text.\n";
    std::string json;
    json.reserve(kPrefix.size() + text.size() + 96);
    json += "{\"type\":\"response.create\",\"response\":{\"instructions\":\"";
    json_escape(json, kPrefix);
    json_escape(json, text);
    json += "\"}}";
    return json;
}

std::string say_log_label(std::string_view speaker) {
    std::string out;
    out.reserve(32);
    for (unsigned char c : speaker) {
        if (out.size() >= 32) {
            break;
        }
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
                        c == '-' || c == '_' || c == '.';
        if (ok) {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && out.front() == ' ') {
        out.erase(out.begin());
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    if (out.empty()) {
        out = "-";
    }
    return out;
}

void scripted_say_set_phase(SayPhase phase) {
    std::lock_guard lock{mailbox().mu};
    mailbox().phase = phase;
}

SayPhase scripted_say_phase() {
    std::lock_guard lock{mailbox().mu};
    return mailbox().phase;
}

SayAccept scripted_say_submit(SayJob job) {
    std::lock_guard lock{mailbox().mu};
    const SayAccept decision = decide_say(mailbox().phase, mailbox().pending.has_value(), job.kana);
    if (decision == SayAccept::PlayNow || decision == SayAccept::Queued) {
        mailbox().pending = std::move(job);
        mailbox().result = SayResult::Pending;
    }
    return decision;
}

SayResult scripted_say_result() {
    std::lock_guard lock{mailbox().mu};
    return mailbox().result;
}

void scripted_say_set_result(SayResult result) {
    std::lock_guard lock{mailbox().mu};
    mailbox().result = result;
}

bool scripted_say_take(SayJob& out) {
    std::lock_guard lock{mailbox().mu};
    if (mailbox().phase != SayPhase::Ready || !mailbox().pending.has_value()) {
        return false;
    }
    out = std::move(*mailbox().pending);
    mailbox().pending.reset();
    return true;
}

bool scripted_say_pending() {
    std::lock_guard lock{mailbox().mu};
    return mailbox().pending.has_value();
}

std::optional<SayJob> scripted_say_abandon() {
    std::lock_guard lock{mailbox().mu};
    if (mailbox().phase != SayPhase::Down || !mailbox().pending.has_value()) {
        return std::nullopt;
    }
    SayJob job = std::move(*mailbox().pending);
    mailbox().pending.reset();
    return job;
}

void scripted_say_reset() {
    std::lock_guard lock{mailbox().mu};
    mailbox().phase = SayPhase::Down;
    mailbox().pending.reset();
    mailbox().result = SayResult::None;
}

} // namespace stackchan::conversation
