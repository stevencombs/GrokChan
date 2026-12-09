// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cmath>
#include <cstdint>
#include <cstddef>

namespace stackchan::app {

// CoreS3 (AW88298) "100%" master volume.
//
// M5Unified's mixer squares the master byte, so amplitude tracks
// (master/255)^2. The old CoreS3 base was 128, which made a request for
// 100 land on master 128: (128/255)^2 ≈ 0.25, about −12 dB below full
// master, and only ~0.12 of full scale after the CoreS3 magnification of 4.
// 255 is the top of setVolume(). With magnification 4 a full-scale sample
// still sits near −6 dB at the I2S clamp, so 100 is loud without the mixer
// hard-clipping a 0 dBFS tone.
inline constexpr std::uint8_t kCores3SpeakerBase = 255;

// Modest makeup on the xAI/Gemini playback copy only. ×2 is +6 dB.
// The mouth and ear LEDs read the source PCM before this gain.
inline constexpr float kCores3PlaybackMakeup = 2.0f;

// master = min(255, base * pct / 100), pct clamped to 0..200.
// Linear in the master byte. The mixer's square is the loudness curve,
// so 50% is about a quarter of the amplitude of 100% (−12 dB), which is
// close to half as loud. Do not square again here.
inline std::uint8_t master_from_percent(std::uint8_t base, std::uint16_t pct) noexcept {
    if (pct > 200) {
        pct = 200;
    }
    const int v = static_cast<int>(base) * static_cast<int>(pct) / 100;
    if (v > 255) {
        return 255;
    }
    if (v < 0) {
        return 0;
    }
    return static_cast<std::uint8_t>(v);
}

// ×gain, then a tanh knee above 0.6 full scale so a hot sample approaches
// ±0.98 instead of flattening into a square wave. gain <= 1 is a copy.
inline std::int16_t soft_limit_sample(std::int16_t sample, float gain) noexcept {
    if (!(gain > 1.001f)) {
        return sample;
    }
    float x = static_cast<float>(sample) * gain / 32768.0f;
    const float ax = std::fabs(x);
    if (ax > 0.6f) {
        const float over = (ax - 0.6f) / gain;
        float shaped = 0.6f + 0.4f * std::tanh(over / 0.25f);
        if (shaped > 0.98f) {
            shaped = 0.98f;
        }
        x = std::copysign(shaped, x);
    }
    int v = static_cast<int>(std::lround(x * 32767.0f));
    if (v > 32767) {
        v = 32767;
    } else if (v < -32767) {
        v = -32767;
    }
    return static_cast<std::int16_t>(v);
}

inline void apply_playback_makeup(std::int16_t* dst, const std::int16_t* src, std::size_t count,
                                  float gain) noexcept {
    if (dst == nullptr || src == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        dst[i] = soft_limit_sample(src[i], gain);
    }
}

} // namespace stackchan::app
