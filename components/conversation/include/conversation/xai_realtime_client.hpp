// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <memory>
#include <string>

#include "conversation/conversation_service.hpp"

namespace stackchan::conversation {

// ConversationService backed by the xAI Speech-to-Speech API
// (wss://api.x.ai/v1/realtime). Server-side VAD and web search. Mic audio is
// G.711 µ-law at 8 kHz, the same light uplink the OpenAI client uses.
class XaiRealtimeClient final : public ConversationService {
public:
    // `api_key` is the xAI API key (Authorization: Bearer ...).
    explicit XaiRealtimeClient(std::string api_key);
    ~XaiRealtimeClient() override;

    XaiRealtimeClient(const XaiRealtimeClient&) = delete;
    XaiRealtimeClient& operator=(const XaiRealtimeClient&) = delete;

    void set_event_callback(EventCallback cb) override;
    tl::expected<void, ConversationError> start(const ConversationConfig& config) override;
    // Replace the persona and send session.update when the socket is up.
    // Used to give the model the synced US Eastern date and time.
    void update_instructions(std::string instructions);
    void stop() override;
    tl::expected<void, ConversationError> push_audio(std::span<const std::int16_t> pcm) override;
    tl::expected<void, ConversationError> commit_audio() override;
    tl::expected<void, ConversationError> submit_tool_result(std::string_view call_id,
                                                             std::string_view output_json) override;
    tl::expected<void, ConversationError> cancel_response() override;
    tl::expected<void, ConversationError> request_attention() override;
    // Ask the live session to speak `text` exactly, in the voice already set
    // on the session. Does not change the voice. Fails with InvalidState when
    // a response is already being generated.
    tl::expected<void, ConversationError> speak_verbatim(std::string_view text);
    ConversationState state() const override;
    std::uint32_t tx_evicted_chunks() const override;

    // HTTP status of the last upgrade attempt. 0 if none, 101 if it succeeded.
    int last_upgrade_status() const;
    // One TLS read of the same upgrade when the status was not 101. Logs the
    // status line, safe headers, and a short body. Does not log the API key.
    void describe_rejected_upgrade();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

// Last non-101 upgrade, for GET /api/status. "{}" until the first rejection.
// Fields: status, cf_ray, body_snippet. No API key, no cookie values.
std::string xai_last_handshake_json();

} // namespace stackchan::conversation
