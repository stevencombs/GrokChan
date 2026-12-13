// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#include "led_task.hpp"

#include <atomic>
#include <cstdint>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "avatar/expression.hpp"
#include "board/nekomimi_led_strip.hpp"
#include "groki_motion/motion.hpp"
#include "hang_diag.hpp"
#include "voice_envelope.hpp"

namespace stackchan::app {

namespace {

constexpr const char* kTag = "led";
// 20 Hz. The diag span only wraps show(), so an unchanged colour leaves
// the heartbeat sitting on led_refresh_exit even while this loop is
// running. g_loops is what proves the task is still scheduled.
constexpr TickType_t kPeriodTicks = pdMS_TO_TICKS(50);
std::atomic<std::uint32_t> g_loops{0};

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

#if CONFIG_GROKCHAN_LED_PROBE
    // Off unless GROKCHAN_LED_PROBE is set. The body LEDs are the PY32 strip.
    if (n == 12) {
        ESP_LOGI(kTag, "led probe: trying PY32 IO14 12x WS2812C (I2C 0x6F) bright white for 1500 ms");
    } else {
        ESP_LOGI(kTag, "led probe: trying primary strip count=%u bright white for 1500 ms", static_cast<unsigned>(n));
    }
    strip.fill(255, 255, 255);
    (void)strip.show();
    vTaskDelay(pdMS_TO_TICKS(1500));
    strip.clear();
    (void)strip.show();
    if (n == 12) {
        board::NekomimiLedStrip::probe_white(9, "GPIO9 Port B OUT (washishi nekomimi)");
        board::NekomimiLedStrip::probe_white(2, "GPIO2 Port A data (washishi CoreS3 alternate)");
        board::NekomimiLedStrip::probe_white(17, "GPIO17 Port C");
    }
#endif
    bool was_talking = false;

    for (;;) {
        g_loops.fetch_add(1, std::memory_order_relaxed);
        if (state.i2c_quiesce.load(std::memory_order_acquire)) {
            vTaskDelay(kPeriodTicks);
            continue;
        }

        const std::uint8_t bright = state.led.brightness.load(std::memory_order_relaxed);
        const auto fx = static_cast<groki_motion::DanceLed>(state.led.fx.load(std::memory_order_relaxed));
        const std::uint32_t now_ms = static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
        const std::uint32_t alert_until = state.led.alert_until_ms.load(std::memory_order_relaxed);
        const bool gold_alert = alert_until != 0 && static_cast<std::int32_t>(alert_until - now_ms) > 0;
        const bool talking = state.conv.voice_state.load(std::memory_order_relaxed) ==
                             static_cast<std::uint8_t>(avatar::VoiceState::Speaking);
        const float mouth = state.face.mouth_open.load(std::memory_order_relaxed);
        const std::uint8_t speak_color = state.led.speak_color.load(std::memory_order_relaxed);
#if CONFIG_GROKCHAN_DIAG
        if (talking != was_talking) {
            if (talking && fx == groki_motion::DanceLed::None) {
                ESP_LOGI(kTag, "speaking LEDs start: %u pixels, envelope %.2f, C64 color %u", static_cast<unsigned>(n),
                         mouth, static_cast<unsigned>(speak_color));
            } else if (talking) {
                ESP_LOGI(kTag, "speaking LEDs held: dance fx=%u owns the strip, pixels 0-%u", static_cast<unsigned>(fx),
                         static_cast<unsigned>(n - 1));
            } else {
                ESP_LOGI(kTag, "speaking LEDs stop: pixels 0-%u off", static_cast<unsigned>(n - 1));
            }
        }
#endif
        if (talking && !was_talking) {
            state.led.peak_mouth.store(mouth, std::memory_order_relaxed);
        } else if (mouth > state.led.peak_mouth.load(std::memory_order_relaxed)) {
            state.led.peak_mouth.store(mouth, std::memory_order_relaxed);
        }
        was_talking = talking;

        // Same envelope as the mouth. Off when idle. Colour steps on syllables.
        // A /mcp/say flash is a short overlay on this same strip. It does not
        // change fx, so when the deadline passes the C64 speech path runs again.
        std::uint8_t pr = 0;
        std::uint8_t pg = 0;
        std::uint8_t pb = 0;
        if (gold_alert) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            pr = scale8(255, gain);
            pg = scale8(170, gain);
            pb = scale8(32, gain);
        } else if (fx == groki_motion::DanceLed::Rainbow) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            hue_to_rgb(static_cast<std::uint8_t>(now_ms / 8), pr, pg, pb);
            pr = scale8(pr, gain);
            pg = scale8(pg, gain);
            pb = scale8(pb, gain);
        } else if (fx == groki_motion::DanceLed::Gold) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            pr = scale8(255, gain);
            pg = scale8(170, gain);
            pb = scale8(32, gain);
        } else if (fx == groki_motion::DanceLed::PinkCyan) {
            const std::uint8_t gain = bright < 96 ? 96 : bright;
            pr = scale8(255, gain);
            pg = scale8(40, gain);
            pb = scale8(180, gain);
        } else if (talking || mouth > 0.02f) {
            // A closed mouth while Speaking used to quantise the 5-bit colour
            // to black, so the strip stayed dark for the whole reply. Hold a
            // floor whenever the session is in Speaking.
            const float paced = (talking && mouth < 0.35f) ? 0.35f : mouth;
            const auto level = speech_led_gain(paced);
            if (level != 0) {
                const auto& src = kC64SpeakPalette[speak_color % kC64SpeakPaletteCount];
                pr = scale8(c64_led_channel(src.r), level);
                pg = scale8(c64_led_channel(src.g), level);
                pb = scale8(c64_led_channel(src.b), level);
            }
        }

        static std::uint8_t last_r = 1;
        static std::uint8_t last_g = 1;
        static std::uint8_t last_b = 1;
        static bool last_show_ok = false;
        if (!last_show_ok || pr != last_r || pg != last_g || pb != last_b) {
            paint(strip, 0, n, pr, pg, pb);
            board::note_py32_rgb(pr, pg, pb);
            DiagSpan refresh{DiagOwner::Led, DiagStage::LedRefreshEnter, DiagStage::LedRefreshExit, "led_refresh",
                             true};
            if (const auto shown = strip.show(); !shown) {
                last_show_ok = false;
                ESP_LOGW(kTag, "strip refresh failed");
            } else {
                last_show_ok = true;
                last_r = pr;
                last_g = pg;
                last_b = pb;
            }
        }
        vTaskDelay(kPeriodTicks);
    }
}

} // namespace

std::uint32_t led_task_loops() noexcept {
    return g_loops.load(std::memory_order_relaxed);
}

void start_led_task(LedTaskArgs& args) {
    // Core 1, priority 2, as on the build where the strip tracked speech.
    // Priority 1 on core 0 sat under Wi-Fi and the USB console, so the loop
    // ran once at boot and then not again.
    xTaskCreatePinnedToCore(led_task_entry, "led", 4096, &args, 2, nullptr, 1);
}

} // namespace stackchan::app
