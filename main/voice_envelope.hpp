// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cmath>
#include <cstdint>
#include <cstddef>

namespace stackchan::app {

// Commodore 64 palette for the speaking LEDs. Black, the greys, white, and
// brown are omitted: they look dim or muddy on the WS2812s. The numbers are
// the classic hex. c64_led_channel() lifts them so the dark red and blue
// still show.
struct Rgb8 {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

inline constexpr Rgb8 kC64SpeakPalette[] = {
    {0x88, 0x00, 0x00}, // red        #880000
    {0xAA, 0xFF, 0xEE}, // cyan       #AAFFEE
    {0xCC, 0x44, 0xCC}, // purple     #CC44CC
    {0x00, 0xCC, 0x55}, // green      #00CC55
    {0x00, 0x00, 0xAA}, // blue       #0000AA
    {0xEE, 0xEE, 0x77}, // yellow     #EEEE77
    {0xDD, 0x88, 0x55}, // orange     #DD8855
    {0xFF, 0x77, 0x77}, // light red  #FF7777
    {0xAA, 0xFF, 0x66}, // light green #AAFF66
    {0x00, 0x88, 0xFF}, // light blue #0088FF
};

inline constexpr std::size_t kC64SpeakPaletteCount = sizeof(kC64SpeakPalette) / sizeof(kC64SpeakPalette[0]);

// Inverse gamma (sqrt). A stored 0x88 red channel becomes ~186, so it is
// visible, and 0 stays off.
inline std::uint8_t c64_led_channel(std::uint8_t channel) noexcept {
    if (channel == 0) {
        return 0;
    }
    const float lifted = std::sqrt(static_cast<float>(channel) / 255.0f);
    const int out = static_cast<int>(lifted * 255.0f + 0.5f);
    return static_cast<std::uint8_t>(out > 255 ? 255 : out);
}

// Gain for the PY32 body LEDs while speaking. The mouth pose already moves
// at 0.33; below a floor the 5-bit WS2812 colour quantises to black, which
// is why the strip stayed dark after the white pulse was replaced with the
// C64 palette. 0 means "not speaking".
inline std::uint8_t speech_led_gain(float mouth) noexcept {
    if (!(mouth > 0.02f)) {
        return 0;
    }
    float m = mouth;
    if (m > 1.0f) {
        m = 1.0f;
    }
    int level = static_cast<int>(m * 255.0f);
    if (level < 160) {
        level = 160;
    }
    level &= ~7;
    if (level > 255) {
        level = 255;
    }
    return static_cast<std::uint8_t>(level);
}

inline float rms_amplitude(const std::int16_t* samples, std::size_t count) noexcept {
    if (samples == nullptr || count == 0) {
        return 0.0f;
    }
    double acc = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double s = static_cast<double>(samples[i]);
        acc += s * s;
    }
    return static_cast<float>(std::sqrt(acc / static_cast<double>(count)) / 32768.0);
}

// One envelope for the mouth and the speaking LEDs. Feed it the RMS of the
// audio that is actually playing. Attack is ~25 ms, release ~100 ms. The
// level is normalised to a running peak so ordinary speech reaches the open
// mouth. A small gate closes it on silence. Color steps on each syllable
// peak, or every 250 ms if no peak arrives.
struct VoiceEnvelope {
    float level{0.0f};
    float running_peak{0.02f};
    float previous{0.0f};
    bool peak_armed{true};
    bool seen_syllable{false};
    std::uint32_t last_ms{0};
    std::uint32_t last_color_ms{0};
    std::uint8_t color{0};

    static constexpr float kAttackMs = 25.0f;
    static constexpr float kReleaseMs = 100.0f;
    static constexpr float kPeakFloor = 0.02f;
    static constexpr float kNoiseRms = 0.012f;
    static constexpr float kNormGate = 0.10f;
    static constexpr float kSyllableOn = 0.55f;
    static constexpr float kSyllableRearm = 0.28f;
    static constexpr std::uint32_t kColorFallbackMs = 250;

    void reset(std::uint32_t now_ms) noexcept {
        level = 0.0f;
        previous = 0.0f;
        running_peak = kPeakFloor;
        peak_armed = true;
        seen_syllable = false;
        last_ms = now_ms;
        last_color_ms = now_ms;
        color = 0;
    }

    // `raw` is RMS / full scale, 0..1. Returns the smoothed level, 0..1.
    float push(float raw, std::uint32_t now_ms) noexcept {
        std::uint32_t dt = 0;
        if (last_ms != 0 && now_ms >= last_ms) {
            dt = now_ms - last_ms;
        }
        if (dt > 300) {
            dt = 300;
        }
        last_ms = now_ms;

        if (raw > running_peak) {
            running_peak = raw;
        } else {
            running_peak = approach(running_peak, kPeakFloor, dt, 700.0f);
        }
        if (running_peak < kPeakFloor) {
            running_peak = kPeakFloor;
        }

        float target = raw / running_peak;
        if (target > 1.0f) {
            target = 1.0f;
        }
        if (raw < kNoiseRms || target < kNormGate) {
            target = 0.0f;
        }

        const float tau = target > level ? kAttackMs : kReleaseMs;
        level = approach(level, target, dt, tau);
        if (level < 0.001f) {
            level = 0.0f;
        }

        const bool syllable = peak_armed && level >= kSyllableOn && previous < kSyllableOn;
        if (level < kSyllableRearm) {
            peak_armed = true;
        }
        if (syllable) {
            peak_armed = false;
            if (seen_syllable) {
                step_color();
            }
            seen_syllable = true;
            last_color_ms = now_ms;
        } else if (seen_syllable && level > 0.20f && now_ms - last_color_ms >= kColorFallbackMs) {
            step_color();
            last_color_ms = now_ms;
        }
        previous = level;
        return level;
    }

private:
    void step_color() noexcept {
        color = static_cast<std::uint8_t>((color + 1) % kC64SpeakPaletteCount);
    }

    static float approach(float current, float target, std::uint32_t dt_ms, float tau_ms) noexcept {
        if (dt_ms == 0 || tau_ms <= 0.0f) {
            return current;
        }
        const float a = 1.0f - std::exp(-static_cast<float>(dt_ms) / tau_ms);
        return current + a * (target - current);
    }
};

} // namespace stackchan::app
