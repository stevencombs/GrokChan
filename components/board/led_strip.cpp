// SPDX-FileCopyrightText: 2026 Kenta IDA <fuga@fugafuga.org>
// SPDX-License-Identifier: BSL-1.0

#include "board/led_strip.hpp"

#include <atomic>

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace stackchan::board {

constexpr const char* kPy32LedTag = "py32-led";

namespace {

// Pack (r,g,b) into the 2-byte RGB565 LE pair the PY32 LED RAM expects.
// Matches the upstream BSP packing (((r&0xF8)<<8) | ((g&0xFC)<<3) | (b>>3)).
inline void pack_rgb565_le(std::uint8_t* out, std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept
{
    const std::uint16_t v = Py32Expander::rgb565(r, g, b);
    out[0] = static_cast<std::uint8_t>(v & 0xFF);       // lo: GGG BBBBB
    out[1] = static_cast<std::uint8_t>((v >> 8) & 0xFF); // hi: RRRRR GGG
}

} // namespace

tl::expected<void, Error> Py32LedStrip::begin()
{
    if (auto r = expander_->set_led_count(count_); !r) return r;
    note_py32_rgb(255, 255, 255);
    fill(255, 255, 255);
    if (auto r = show(); !r) return r;
    ESP_LOGI(kPy32LedTag, "PY32 LED self-test: %u WS2812C white for 1000 ms (IO14, I2C 0x6F)",
             static_cast<unsigned>(count_));
    vTaskDelay(pdMS_TO_TICKS(1000));
    clear();
    if (auto r = show(); !r) return r;
    ESP_LOGI(kPy32LedTag, "PY32 LED init ok: %u WS2812C on IO14 (I2C 0x6F)", static_cast<unsigned>(count_));
    note_py32_init_ok();
    return {};
}

void Py32LedStrip::clear() noexcept
{
    buf_.fill(0);
}

void Py32LedStrip::fill(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept
{
    for (std::size_t i = 0; i < count_; ++i) {
        pack_rgb565_le(&buf_[i * 2], r, g, b);
    }
}

void Py32LedStrip::set(std::size_t index, std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept
{
    if (index >= count_) return;
    pack_rgb565_le(&buf_[index * 2], r, g, b);
}

namespace {
std::atomic<std::uint32_t> g_refresh_ok{0};
std::atomic<std::uint32_t> g_refresh_fail{0};
std::atomic<int> g_last_err{0};
std::atomic<std::uint32_t> g_last_rgb{0};
std::atomic<std::uint32_t> g_last_show_ms{0};
std::atomic<bool> g_init_ok{false};
} // namespace

void note_py32_init_ok() noexcept {
    g_init_ok.store(true, std::memory_order_relaxed);
}

void note_py32_rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    g_last_rgb.store((static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) | b,
                     std::memory_order_relaxed);
}

Py32LedCounters py32_led_counters() noexcept {
    return Py32LedCounters{g_init_ok.load(std::memory_order_relaxed), g_refresh_ok.load(std::memory_order_relaxed),
                           g_refresh_fail.load(std::memory_order_relaxed), g_last_err.load(std::memory_order_relaxed),
                           g_last_rgb.load(std::memory_order_relaxed), g_last_show_ms.load(std::memory_order_relaxed)};
}

tl::expected<void, Error> Py32LedStrip::show()
{
    auto fail = [](Error err) {
        g_refresh_fail.fetch_add(1, std::memory_order_relaxed);
        g_last_err.store(static_cast<int>(err), std::memory_order_relaxed);
        g_last_show_ms.store(static_cast<std::uint32_t>(esp_timer_get_time() / 1000), std::memory_order_relaxed);
        return tl::unexpected{err};
    };
    if (auto r = expander_->write_led_colors(buf_.data(), count_); !r) return fail(r.error());
    if (auto r = expander_->refresh_leds(); !r) return fail(r.error());
    g_refresh_ok.fetch_add(1, std::memory_order_relaxed);
    g_last_err.store(0, std::memory_order_relaxed);
    g_last_show_ms.store(static_cast<std::uint32_t>(esp_timer_get_time() / 1000), std::memory_order_relaxed);
    return {};
}

} // namespace stackchan::board
