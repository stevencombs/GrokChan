// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "voice_envelope.hpp"
#include "test_support.hpp"

using stackchan::app::c64_led_channel;
using stackchan::app::kC64SpeakPalette;
using stackchan::app::kC64SpeakPaletteCount;
using stackchan::app::VoiceEnvelope;

int main() {
    CHECK(kC64SpeakPaletteCount == 10);
    CHECK(kC64SpeakPalette[0].r == 0x88);
    CHECK(kC64SpeakPalette[4].b == 0xAA);
    // Dark C64 red and blue are lifted; black stays off.
    CHECK(c64_led_channel(0) == 0);
    CHECK(c64_led_channel(0x88) > 0x88);
    CHECK(c64_led_channel(0xAA) > 0xAA);
    CHECK(c64_led_channel(0xFF) >= 250);
    // A mouth that is open enough to see must light the body LEDs.
    CHECK(stackchan::app::speech_led_gain(0.0f) == 0);
    CHECK(stackchan::app::speech_led_gain(0.02f) == 0);
    CHECK(stackchan::app::speech_led_gain(0.33f) >= 160);
    CHECK(stackchan::app::speech_led_gain(1.0f) >= 248);

    VoiceEnvelope env;
    env.reset(1000);
    // Silence stays shut.
    CHECK(env.push(0.0f, 1020) < 0.05f);
    CHECK(env.push(0.001f, 1040) < 0.05f);

    // A normal syllable, after the running peak settles on it, opens the mouth.
    float level = 0.0f;
    for (int i = 0; i < 8; ++i) {
        level = env.push(0.08f, static_cast<std::uint32_t>(1100 + i * 20));
    }
    CHECK(level > 0.66f);
    const auto color_after_first = env.color;

    // Drop into silence: the gate closes and the release falls through mid.
    for (int i = 0; i < 8; ++i) {
        level = env.push(0.0f, static_cast<std::uint32_t>(1300 + i * 20));
    }
    CHECK(level < 0.33f);

    // The next syllable steps the color.
    env.push(0.0f, 1500);
    float again = 0.0f;
    for (int i = 0; i < 8; ++i) {
        again = env.push(0.08f, static_cast<std::uint32_t>(1520 + i * 20));
    }
    CHECK(again > 0.66f);
    CHECK(env.color != color_after_first);

    // Louder playback (4× RMS, about +12 dB) still tracks the shape. Once
    // the running peak catches the new level, a half-as-loud window is not
    // stuck fully open.
    VoiceEnvelope loud;
    loud.reset(2000);
    for (int i = 0; i < 6; ++i) {
        loud.push(0.32f, static_cast<std::uint32_t>(2020 + i * 20));
    }
    const float half = loud.push(0.16f, 2200);
    CHECK(half > 0.20f);
    CHECK(half < 0.85f);

    return avtest::finish("voice_envelope");
}
