// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#include "led_task.hpp"

#include <cstdint>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "avatar/expression.hpp"
#include "groki_motion/motion.hpp"
#include "hang_diag.hpp"

namespace stackchan::app {

namespace {

constexpr const char* kTag = "led";
// 10 Hz. Faster refresh crowded core 1 and dropped screen taps.
constexpr TickType_t kPeriodTicks = pdMS_TO_TICKS(100);
constexpr std::uint32_t kTalkColorMs = 200;

inline std::uint8_t scale8(std::uint8_t c, std::uint8_t gain) noexcept {
    return static_cast<std::uint8_t>((static_cast<std::uint16_t>(c) * gain) / 255);
}

// hue 0..255, full saturation and value.
void hue_to_rgb(std::uint8_t hue, std::uint8_t& r, std::uint8_t& g, std::uint8_t& b) noexcept {
    const std::uint8_t sector = static_cast<std::uint8_t>(hue / 43); // 0..5
    const std::uint8_t frac = static_cast<std::uint8_t>((hue % 43) * 6);
    const std::uint8_t q = static_cast<std::uint8_t>(255 - frac);
    switch (sector) {
    case 0:
        r = 255;
        g = frac;
        b = 0;
        break;
    case 1:
        r = q;
        g = 255;
        b = 0;
        break;
    case 2:
        r = 0;
        g = 255;
        b = frac;
        break;
    case 3:
        r = 0;
        g = q;
        b = 255;
        break;
    case 4:
        r = frac;
        g = 0;
        b = 255;
        break;
    default:
        r = 255;
        g = 0;
        b = q;
        break;
    }
}

void paint(board::LedStrip& strip, std::size_t begin, std::size_t end, std::uint8_t r, std::uint8_t g,
           std::uint8_t b) noexcept {
    for (std::size_t i = begin; i < end; ++i) {
        strip.set(i, r, g, b);
    }
}

#if CONFIG_GROKCHAN_DIAG
// One colour on one index range, the rest dark, held long enough to see.
void diag_hold(board::LedStrip& strip, std::size_t n, std::size_t begin, std::size_t end, std::uint8_t r,
               std::uint8_t g, std::uint8_t b, const char* which) {
    for (std::size_t i = 0; i < n; ++i) {
        strip.set(i, 0, 0, 0);
    }
    const std::size_t last = end < n ? end : n;
    paint(strip, begin, last, r, g, b);
    (void)strip.show();
    ESP_LOGI(kTag, "diag self-test: %s pixels %u-%u rgb=%u,%u,%u for 700 ms (strip size %u)", which,
             static_cast<unsigned>(begin), static_cast<unsigned>(end - 1), r, g, b, static_cast<unsigned>(n));
    vTaskDelay(pdMS_TO_TICKS(700));
}
#endif

void led_task_entry(void* arg) {
    auto& args = *static_cast<LedTaskArgs*>(arg);
    auto& strip = *args.strip;
    auto& state = *args.state;
    const std::size_t n = strip.size();
    if (n == 0) {
        ESP_LOGW(kTag, "strip size = 0, exiting");
        vTaskDelete(nullptr);
        return;
    }

    // Left half is the power light. Right half is the right ear
    // (indices 9..17 when the chain is 18). It changes colour only while
    // the bot is speaking. A 2-LED strip uses index 1 for that ear.
    const std::size_t right = n < 2 ? n : n / 2;
#if CONFIG_GROKCHAN_DIAG
    // Wiring check, before the animation loop. Left red, then right blue,
    // then one pixel at a time so a photo shows which index is which ear.
    diag_hold(strip, n, 0, 9, 255, 0, 0, "left ear");
    diag_hold(strip, n, 9, 18, 0, 0, 255, "right ear");
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            strip.set(j, 0, 0, 0);
        }
        strip.set(i, 0, 180, 0);
        (void)strip.show();
        ESP_LOGI(kTag, "diag walk: pixel %u/%u rgb=0,180,0 for 150 ms", static_cast<unsigned>(i),
                 static_cast<unsigned>(n));
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    for (std::size_t i = 0; i < n; ++i) {
        strip.set(i, 0, 0, 0);
    }
    (void)strip.show();
#endif
    std::uint32_t next_hue_ms = 0;
    std::uint8_t hue = 0;
    bool was_talking = false;

    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        if (state.i2c_quiesce.load(std::memory_order_acquire)) {
            vTaskDelayUntil(&last_wake, kPeriodTicks);
            continue;
        }

        const std::uint8_t bright = state.led.brightness.load(std::memory_order_relaxed);
        const auto fx = static_cast<groki_motion::DanceLed>(state.led.fx.load(std::memory_order_relaxed));
        const bool talking = state.conv.voice_state.load(std::memory_order_relaxed) ==
                             static_cast<std::uint8_t>(avatar::VoiceState::Speaking);
        const std::uint32_t now_ms = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
        if (talking && (!was_talking || static_cast<std::int32_t>(now_ms - next_hue_ms) >= 0)) {
            hue = static_cast<std::uint8_t>(esp_random());
            next_hue_ms = now_ms + kTalkColorMs;
        }
        std::uint8_t talk_r = 0, talk_g = 0, talk_b = 0;
        if (talking) {
            hue_to_rgb(hue, talk_r, talk_g, talk_b);
        }
#if CONFIG_GROKCHAN_DIAG
        if (talking != was_talking) {
            if (talking && fx == groki_motion::DanceLed::None) {
                const std::uint8_t talk_gain_now = bright < 64 ? 64 : bright;
                ESP_LOGI(
                    kTag,
                    "speaking LEDs start: pixels %u-%u rgb=%u,%u,%u gain=%u power=%u (voice Speaking, not a dance)",
                    static_cast<unsigned>(right), static_cast<unsigned>(n - 1), scale8(talk_r, talk_gain_now),
                    scale8(talk_g, talk_gain_now), scale8(talk_b, talk_gain_now), talk_gain_now, bright);
            } else if (talking) {
                ESP_LOGI(kTag, "speaking LEDs held: dance fx=%u owns the strip, pixels 0-%u", static_cast<unsigned>(fx),
                         static_cast<unsigned>(n - 1));
            } else {
                ESP_LOGI(kTag, "speaking LEDs stop: pixels %u-%u cleared", static_cast<unsigned>(right),
                         static_cast<unsigned>(n - 1));
            }
        }
#endif
        was_talking = talking;

        // Right half is the right ear (indices 9..17 on the 18-LED chain).
        // A saved brightness of 0 would hide that cycle; keep a floor so
        // speech still lights it. The power light on the left stays at the
        // user's gain.
        const std::uint8_t talk_gain = bright < 64 ? 64 : bright;
        if (fx == groki_motion::DanceLed::Rainbow) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            std::uint8_t r = 0, g = 0, b = 0;
            hue_to_rgb(static_cast<std::uint8_t>(now_ms / 8), r, g, b);
            paint(strip, 0, n, scale8(r, gain), scale8(g, gain), scale8(b, gain));
        } else if (fx == groki_motion::DanceLed::Gold) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            paint(strip, 0, n, scale8(255, gain), scale8(170, gain), scale8(32, gain));
        } else if (fx == groki_motion::DanceLed::PinkCyan) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            paint(strip, 0, right, scale8(255, gain), scale8(40, gain), scale8(120, gain));
            paint(strip, right, n, scale8(40, gain), scale8(210, gain), scale8(255, gain));
        } else {
            paint(strip, 0, right, scale8(255, bright), scale8(255, bright), scale8(220, bright));
            if (talking) {
                paint(strip, right, n, scale8(talk_r, talk_gain), scale8(talk_g, talk_gain), scale8(talk_b, talk_gain));
            } else {
                paint(strip, right, n, 0, 0, 0);
            }
        }

        {
            DiagSpan refresh{DiagOwner::Led, DiagStage::LedRefreshEnter, DiagStage::LedRefreshExit, "led_refresh",
                             true};
            if (const auto shown = strip.show(); !shown) {
                ESP_LOGW(kTag, "strip refresh failed");
            }
        }
        vTaskDelayUntil(&last_wake, kPeriodTicks);
    }
}

} // namespace

void start_led_task(LedTaskArgs& args) {
    xTaskCreatePinnedToCore(led_task_entry, "led", 4096, &args, 2, nullptr, 1);
}

} // namespace stackchan::app
